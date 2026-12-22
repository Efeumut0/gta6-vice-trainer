// VI Emotes' pose engine 1.0.64 (https://github.com/skicarver522/VI-Emotes, poseplug/src/plugin.cpp), MIT: see
// licenses/VIEmotes.txt. The direct C++ interface at the end follows its Kerosene add-on.
// Changed here: no VISE host, no mouse hook and none of the hooks that hide keys and pads from other mods;
// switching off disables the hooks but keeps them, as a pose thread may still be inside one.

#include "pose_engine.hpp"
#include "pose_core.hpp"
#include "MinHook.h"

#include <windows.h>
#include <intrin.h>
#include <xaudio2.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdarg>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

using vise_log_level_t = int;
#define VISE_LOG_INFO 0
#define VISE_LOG_WARN 1
#define VISE_LOG_ERROR 2

namespace {

vi_pose::LogFn g_log_fn = nullptr;
bool g_ready = false;
void* g_hook_eval_target = nullptr;
void* g_hook_fast_target = nullptr;
void* g_hook_cloth_target = nullptr;
void* g_hook_expr_target = nullptr;
void* g_hook_shop_target = nullptr;

using namespace vip;

// ---- game build 1.0.2.1 ------------------------------------------------------------------------
constexpr uint64_t kEvalPoseRva = 0x04DA5740u;
constexpr uint8_t kEvalPoseStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
// Fast/LOD pose job (runs instead of eval_pose for crowd/distant peds with skel_comp[0x71] != 0)
constexpr uint64_t kFastPoseJobRva = 0x048AB040u;
constexpr uint8_t kFastPoseJobStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
// Cloth simulation job that runs before eval_pose and reads the ped's animation frame
constexpr uint64_t kClothJobRva = 0x048B0590u;
constexpr uint8_t kClothJobStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57, 0x55, 0x53};
// crExpressions job (computes MH_* muscle helpers & RB_* roll bones from SKEL_* channels in frame)
constexpr uint64_t kExprJobRva = 0x0435EC20u;
constexpr uint8_t kExprJobStart[] = {0x41, 0x57, 0x41, 0x56, 0x41, 0x54, 0x56, 0x57, 0x53, 0x48, 0x83, 0xEC};
// ECS component type index for skeleton component (verified via enqueue_pose at 0x048AA630)
constexpr uint64_t kSkelCompIdxRva = 0x0AB7F600u;
// Official GTA VI spatial ped grid (verified via PED::GET_CLOSEST_PED at 0x04BEB910 -> 0x04F8D270)
constexpr uint64_t kPedSpatialGridPtrRva = 0x0AB72E08u;
// Global entity pool table g_EntityPools[32] (verified via PED::GET_PED_NEARBY_PEDS at 0x04BEAE36)
constexpr uint64_t kEntityPoolsRva = 0x0ABBE7C0u;

struct GameFn {
    uint64_t rva;
    uint8_t start[10];
};
// handle -> entity pointer (what every native that takes a ped handle calls)
constexpr GameFn kHandleToEntity{0x0526E340u, {0x56, 0x48, 0x83, 0xEC, 0x20, 0xE8, 0x86, 0x8F, 0x1C, 0xFB}};
// entity pointer -> 16-byte script handle (called by PED::GET_PED_NEARBY_PEDS at 0x04BEAF12)
constexpr GameFn kEntityToHandle{0x01FBBAC0u, {0x56, 0x57, 0x53, 0x48, 0x83, 0xEC, 0x20, 0xC5, 0xF8, 0x57}};
// CPed* -> pose state (the rcx of eval_pose)
constexpr GameFn kPedSkeleton{0x04E258A0u, {0x56, 0x48, 0x83, 0xEC, 0x20, 0x48, 0x89, 0xCE, 0xE8, 0x43}};
// CPed*, bone tag (joaat of "SKEL_...") -> bone index (PED::GET_PED_BONE_INDEX's body)
constexpr GameFn kBoneIndex{0x04BEA240u, {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x48, 0x85, 0xC9, 0x74}};
// pose state, bone -> parent bone or -1
constexpr GameFn kParentOf{0x04DA5A50u, {0x4C, 0x8B, 0x41, 0x18, 0x8B, 0x81, 0xD0, 0x01, 0x00, 0x00}};
// enqueue_pose signature check (confirms kSkelCompIdxRva and job/owner offsets on 1.0.2.1)
constexpr GameFn kEnqueuePose{0x048AA630u, {0x41, 0x56, 0x56, 0x57, 0x55, 0x53, 0x48, 0x83, 0xEC, 0x20}};
// Spatial ped grid query & entity pool signature checks (confirm offsets on 1.0.2.1)
constexpr GameFn kGetClosestPedBody{0x04BEB910u, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57}};
constexpr GameFn kQueryPedGrid{0x04F8D270u, {0x48, 0x83, 0xEC, 0x58, 0xC4, 0xE2, 0x79, 0x18, 0xC2, 0x4C}};
constexpr GameFn kGetNearbyPedsBody{0x04BEAD50u, {0x41, 0x57, 0x41, 0x56, 0x41, 0x55, 0x41, 0x54, 0x56, 0x57}};

// Engine pause flags (GTA VI 1.0.2.1):
//   0x07446278: fwTimer::sm_uPauseFlags (set by Pause Menu UIApp 0x02356950 -> AddPauseReason(1))
//   0x0ABBE2E0: fwTimer::sm_bUserPause  (set by MISC::SET_GAME_PAUSED)
//   0x0ABBE2E1: fwTimer::sm_bSystemPause (set by system pause 0x008788B0)
//   0x074F8AB8: Audio engine singleton pointer; *(uint32_t*)(aud + 0x0C) & 0x0C is Pause/System audio mute mask
constexpr uint64_t kPauseTimerFlagRva = 0x07446278u;
constexpr uint64_t kPauseUserFlagRva = 0x0ABBE2E0u;
constexpr uint64_t kPauseSysFlagRva = 0x0ABBE2E1u;
constexpr uint64_t kAudioEnginePtrRva = 0x074F8AB8u;
constexpr GameFn kPauseTimerFn{0x04F7B6A0u, {0x80, 0x3D, 0xD1, 0xAB, 0x4C, 0x02, 0x00, 0x0F, 0x95, 0xC0}};
constexpr GameFn kPauseUserFn{0x0523C900u, {0x8A, 0x05, 0xDA, 0x19, 0x98, 0x05, 0xC3, 0xCC, 0xCC, 0xCC}};
constexpr GameFn kPauseSysFn{0x0523C910u, {0x0F, 0xB6, 0x05, 0xCA, 0x19, 0x98, 0x05, 0xC3, 0xCC, 0xCC}};
constexpr GameFn kAudioEngineFn{0x052459F0u, {0x48, 0x8B, 0x05, 0xC1, 0x30, 0x2B, 0x02, 0xC3, 0xCC, 0xCC}};

// Engine shop menu / UI state (GTA VI 1.0.2.1):
//   0x03E8E790: MISC::_ON_SHOP_MENU_TOGGLED(bool open)
//   0x068BECC0: g_CurrentShopHash (0xFFFFFFFF outside shops; set by _TELEMETRY_SHOP_ENTRY, cleared by _TELEMETRY_SHOP_EXIT)
//   0x0AB73228: UI state singleton pointer (+0x3128 ui_state, +0x311C script_ui_state_hash)
constexpr uint64_t kShopToggleRva = 0x03E8E790u;
constexpr uint8_t kShopToggleStart[] = {0x56, 0x57, 0x48, 0x83, 0xEC, 0x28, 0x83, 0x79, 0x10, 0x00, 0x48, 0x89};
constexpr uint64_t kCurrentShopHashRva = 0x068BECC0u;
constexpr uint64_t kUiStateMgrPtrRva = 0x0AB73228u;
constexpr GameFn kShopEntryFn{0x026332B0u, {0x89, 0x0D, 0x0A, 0xBA, 0x28, 0x04, 0xC5, 0xF8, 0x10, 0x02}};
constexpr GameFn kShopExitFn{0x05EB7C00u, {0xC5, 0xF8, 0x57, 0xC0, 0xC7, 0x05, 0xB2, 0x70, 0xA0, 0x00}};
constexpr GameFn kUiStateFn{0x05F360A0u, {0x48, 0x8B, 0x05, 0x81, 0xD1, 0xC3, 0x04, 0x89, 0x88, 0x28}};

using NativeWrapFn = void(void* ctx);

using EvalPoseFn = uintptr_t(void* state, float* frame, uint8_t* records, uintptr_t defaults);
using JobFn = uint8_t(void* job);
using HandleToEntityFn = void*(const void* handle16);
using EntityToHandleFn = void(void* entity, void* out_handle16, int type);
using PedSkeletonFn = void*(void* ped);
using BoneIndexFn = int(void* ped, uint32_t tag);
using ParentOfFn = int(void* state, int bone);
using QueryPedGridFn = int(void* grid, const float* center_vec4, float radius, void* out_entries, int max_results, uint8_t flag);

enum PassKind : int { kPassPose = 0, kPassCloth = 1, kPassExpr = 2, kPassFastPose = 3 };

constexpr float kBlendIn = 0.30f;
constexpr float kBlendSwitch = 0.30f; // smooth switch so cloth sleeves don't snag on fast arm whips
constexpr float kBlendOut = 0.35f;
constexpr float kHelperFadeIn = 0.40f; // guard mode: arm helpers ease from bind back to live after a blend/switch
constexpr int kMaxBones = 4096;
constexpr int kSlots = 768;
constexpr double kDormantMax = 30.0;  // s an NPC slot waits (in sync) for a skeleton before reporting `lost`
constexpr double kFreeAfter = 5.0;    // seconds a retired Active waits before it is freed

// ---- shared between the script tick (writer) and the pose threads (readers) ---------------------

struct Active {
    std::shared_ptr<const Clip> clip_ref; // keeps the clip alive; pose threads use `clip`
    const Clip* clip = nullptr;
    std::string clip_name;
    std::vector<int> entry_bone;
    int skel_root_bone = -1;
    int rb_arm[2]{-1, -1};            // RB_L_ArmRoll, RB_R_ArmRoll (for LOD NPCs without crExpressions)
    int rb_fore[2]{-1, -1};           // RB_L_ForeArmRoll, RB_R_ForeArmRoll (for LOD NPCs without crExpressions)
    // Unwritten shoulder/arm helper bones (subtrees under clavicles, upperarms, forearms, hands)
    std::vector<int> arm_helpers;
    std::vector<Q> bind_scale;        // per bone: default scale float4 from def+0x20 (verified 0x04DA5AC9)
    const uint8_t* hlp_cached_records = nullptr;
    int hlp_cached_rec_n = 0;
    std::vector<int> hlp_rot_idx;
    std::vector<int> hlp_pos_idx;
    std::vector<int> hlp_scl_idx;
    std::atomic<float> mt_hlp_deg{0.0f};
    std::atomic<float> mt_hlp_mm{0.0f};
    std::atomic<float> mt_hlp_scl{0.0f};
    bool hlp_peak_logged = false;
    // 1.0.62: immutable prefix groups covering 0..used_max_bone so trailing dynamic weapon/prop
    // groups (e.g. 902 <-> 904) never cause re-arm storms or bail=3 frame drops.
    struct SkelPrefixGrp {
        const uint8_t* ptr = nullptr;
        uint16_t cnt = 0;
    };
    static constexpr int kMaxPrefixGrps = 8;
    SkelPrefixGrp prefix_grps[kMaxPrefixGrps]{};
    int prefix_cnt = 0;
    int prefix_covered = 0;
    int grp0_cnt = 0;
    int used_max_bone = 0;
    // Loop-1 vs Loop-N full 817-bone diff + loop-wrap & post-blend cloth/expression solver reset
    bool blend_reset_done = false;
    double hlp_live_t = -1.0;
    bool fixed_facing = false;        // group emote partner: face the entity heading, never the live pose's 180 flip
    double dormant_t = 0.0;           // wall time this NPC slot went dormant (state == nullptr: no skeleton yet)
    std::atomic<int> seen{0};         // pose/fast-pose passes that matched this slot's skeleton
    std::atomic<int> bail{0};         // why apply() last gave up: 1 prep, 2 frame, 3 bone count, 4 posed mask
    int dg_seen = -1;                 // script tick: last seen `seen`
    double dg_seen_t = 0.0;           // wall time `seen` last advanced
    int dg_calls = -1;                // NPC diagnostics (script tick only): last seen pose-pass call count
    double dg_prog_t = 0.0;           // wall time the pose pass last advanced for this slot         // anim time the emote reached full weight (guard-mode helper fade-in)
    int last_loop_idx = 0;
    bool snap_taken = false;
    double snap_phase = -1.0;
    int snap_loop_idx = 0;
    std::vector<Q> snap_rot;
    std::vector<V3> snap_pos;
    std::vector<uint8_t> snap_has_r;
    std::vector<uint8_t> snap_has_p;
    std::atomic<bool> diff_ready{false};
    std::string diff_report;
    void* ped = nullptr;
    void* state = nullptr;
    uint8_t handle[16]{};
    double t_start = 0;               // clip playback clock origin (synced/phase-matched)
    double t_origin = 0.0;            // original emote clock origin (preserved across stand<->walk keep_phase)
    double origin_intro = -1.0;       // 1.0.59: intro length (s) of the timeline t_origin belongs to; <0 = this clip's
    double t_created = 0;             // wall-clock creation time (drives blend-in and timeout)
    float blend_in = kBlendIn;
    std::atomic<float> rate{1.0f};    // playback speed multiplier (walking stride sync)
    bool rate_driven = false;
    double anim_t = 0.0;
    double last_eval_now = 0.0;
    std::atomic<double> t_stop{0};    // 0 while playing (anim clock)
    std::atomic<double> t_stop_wall{0}; // wall-clock stop time for guaranteed retirement
    std::atomic<bool> finished{false};
    std::atomic<int> in_use{0};       // pose threads inside apply()
    double retired_at = 0;

    std::mutex mtx;                   // pose threads: prepare / evaluate one at a time
    std::atomic<int> prep{0};         // 0 not yet, 1 ready, -1 failed
    Skeleton skel;
    Retarget rt;
    std::vector<Q> live_lrot;         // cached standing idle rotations for seamless clip switches
    std::vector<V3> live_lpos;        // cached standing idle positions for seamless clip switches
    std::vector<int> chosen_pos;      // cached body offset bone indices
    bool live_legs_complete = false;
    std::vector<Q> rot;
    std::vector<V3> pos;
    std::vector<int> rot_index;       // per written bone: frame float index, -1 = cannot write
    std::vector<int> shared_check;
    std::vector<int> masked;
    std::vector<uint8_t> writable;    // per written bone: 1 if actually writable into frame
    std::vector<Q> fallback_lrot;     // per written bone: actual local rot when writable == 0
    std::vector<uint8_t> posed_mask;  // per bone: 1 if slot_table[b] != -1

    // filled by the pose thread, logged by the tick
    std::atomic<int> calls{0};
    std::atomic<int> cloth_calls{0};
    std::atomic<int> expr_calls{0};
    std::atomic<int> job_skips{0};
    std::atomic<int> written{0};
    std::atomic<int> pos_written{0};
    std::atomic<int> no_track{0};
    std::atomic<int> shared{0};
    std::atomic<bool> reported{false};
    std::string note;
};

struct HandIKSlot {
    std::atomic<float> dx{0.0f};      // ped canonical body frame: +X right (m)
    std::atomic<float> dy{0.0f};      // ped canonical body frame: +Y forward (m)
    std::atomic<float> dz{0.0f};      // ped canonical body frame: +Z up (m)
    std::atomic<float> w{0.0f};       // 0..1 blend weight
    std::atomic<double> stamp{0.0};   // anim_now_s() of last update (auto-decays if stale)
};

struct Slot {
    std::atomic<Active*> cur{nullptr};
    std::atomic<Active*> prev{nullptr}; // the clip it is blending away from
    std::mutex frame_mtx;               // serializes per-ped frame writes across worker threads
    const float* last_frame = nullptr;  // per-frame dedup: avoids compounding slerps across cloth/expr/pose passes
    double last_write_time = 0.0;
    int last_ch_idx = -1;
    uint32_t last_ch_bits[4]{};
    // Cloth/expression solver reset wave (sets [solver+0x207] |= 0x10 on each distinct solver once per wave)
    std::atomic<uint32_t> reset_gen{0};
    uint32_t reset_done_gen = 0;
    void* reset_done_solvers[8]{};
    int reset_done_cnt = 0;
    double rearm_t = 0.0;               // script tick: wall time this slot was last re-armed (stale recovery)
    int dbg_bc = 0;                     // 1.0.63 diag: last seen bone count of the slot-0 skeleton
    HandIKSlot hand_ik[2];              // 0 = L arm, 1 = R arm (group emote height-aware 3D hand contact IK)
};

struct Plugin {
    uint64_t base = 0;
    EvalPoseFn* original = nullptr;
    JobFn* fast_pose_original = nullptr;
    JobFn* cloth_original = nullptr;
    JobFn* expr_original = nullptr;
    NativeWrapFn* shop_toggle_original = nullptr;
    HandleToEntityFn* handle_to_entity = nullptr;
    EntityToHandleFn* entity_to_handle = nullptr;
    PedSkeletonFn* ped_skeleton = nullptr;
    BoneIndexFn* bone_index = nullptr;
    ParentOfFn* parent_of = nullptr;
    QueryPedGridFn* query_ped_grid = nullptr;
    bool ped_grid_ready = false;
    bool ped_pool_ready = false;
    int last_scan_total = -1;
    std::atomic<int> cloth_d2_4{0};
    std::atomic<int> cloth_sig_miss{0};
    std::atomic<int> cloth_resets{0};
    std::atomic<int> npc_cloth_hits{0};
    Slot slots[kSlots];
    std::atomic<int> slot_hi{0};      // highest active slot index + 1 (fast scan on pose/cloth/expr hooks)
    std::vector<Active*> retired;     // freed by the tick once no pose thread can hold them
    std::mutex clips_mtx;
    std::map<std::string, std::shared_ptr<const Clip>> clips; // loaded clips (shared with background preloader)
    std::map<std::string, double> clip_used;
    std::atomic<bool> preload_stop{false};
    std::atomic<int> preload_done_cnt{-1};
    HANDLE preload_thread = nullptr;
    std::vector<std::wstring> poses_dirs;
    double log_t = 0;
    double dg_t = 0;                       // NPC slot diagnostics timer
    double stale_t = 0;                    // stale NPC report timer
    std::atomic<int> dg_lost{0}, dg_rebind{0}, dg_reject{0}, dg_dormant{0}, dg_rearm{0}, dg_rearm_bc{0};

    // v1.2.1 arm tuning (<game>/plugins/vi-emotes-pose.ini, [arms]; re-read on every player `play`)
    std::wstring ini_path;
    std::atomic<bool> arm_elbow_hinge{false};  // v1.2 forced elbow hinge + GTA VI bind forearm twist
    std::atomic<bool> arm_clav_clamp{false};   // v1.2 clavicle soft-clamp (~32 deg from bind)
    std::atomic<bool> finger_game_palm{true};  // v1.0.51 game metacarpals + clip-local fingers
    std::atomic<int> arm_helper_mode{1};       // 0 = live helpers (v1.1.1), 1 = guard runaway helpers, 2 = full bind reset (v1.2)
    std::atomic<float> arm_helper_max_deg{75.0f};
    std::atomic<float> arm_helper_max_mm{80.0f};
    std::atomic<bool> diag_loop_diff{false};
    std::string arm_cfg_logged;

    // Shared pausable clock (freezes both animation playback and music on game pause)
    std::mutex pause_mtx;
    bool pause_flags_ready = false;
    bool audio_pause_ready = false;
    std::atomic<bool> paused{false};
    std::atomic<bool> luau_paused{false};
    std::atomic<bool> engine_paused{false};
    std::atomic<double> pause_start{0.0};
    std::atomic<double> pause_accum{0.0};
    std::atomic<uint32_t> last_pause_flags{0};
    std::atomic<double> last_resume_dt{-1.0};
    std::atomic<bool> pause_stop{false};
    HANDLE pause_thread = nullptr;
    bool last_reported_paused = false;

    // Engine shop menu / UI state watcher (blocks emote wheel in clothing stores, barbers, shops)
    bool shop_hash_ready = false;
    bool ui_state_ready = false;
    std::atomic<bool> shop_menu_open{false};
    bool last_reported_shop = false;
    bool last_reported_in_shop = false;
    uint32_t last_ui_state = 0;
    uint32_t last_script_ui_hash = 0;
};

// ---- Sample-accurate XAudio2 emote music player (supports true pause/resume & gapless loops) ----

struct WavData {
    WAVEFORMATEX fmt{};
    std::vector<uint8_t> pcm;
};

bool load_wav_file(const std::wstring& path, WavData& out)
{
    FILE* f = nullptr;
    if (_wfopen_s(&f, path.c_str(), L"rb") != 0 || !f)
        return false;
    uint8_t riff[12]{};
    bool ok = (std::fread(riff, 1, 12, f) == 12 && std::memcmp(riff, "RIFF", 4) == 0 &&
               std::memcmp(riff + 8, "WAVE", 4) == 0);
    bool have_fmt = false;
    bool have_data = false;
    while (ok && (!have_fmt || !have_data)) {
        uint8_t chdr[8]{};
        if (std::fread(chdr, 1, 8, f) != 8)
            break;
        uint32_t csz = 0;
        std::memcpy(&csz, chdr + 4, 4);
        if (std::memcmp(chdr, "fmt ", 4) == 0 && csz >= 16 && csz <= 1024) {
            std::vector<uint8_t> fb(csz);
            if (std::fread(fb.data(), 1, csz, f) != csz) {
                ok = false;
                break;
            }
            std::memset(&out.fmt, 0, sizeof(out.fmt));
            std::memcpy(&out.fmt, fb.data(), std::min<size_t>(csz, sizeof(WAVEFORMATEX)));
            out.fmt.cbSize = 0;
            if ((out.fmt.wFormatTag == WAVE_FORMAT_PCM || out.fmt.wFormatTag == WAVE_FORMAT_IEEE_FLOAT) &&
                out.fmt.nChannels >= 1 && out.fmt.nChannels <= 8 && out.fmt.nSamplesPerSec >= 8000)
                have_fmt = true;
        } else if (std::memcmp(chdr, "data", 4) == 0 && csz > 0 && csz < 128u * 1024u * 1024u) {
            out.pcm.resize(csz);
            if (std::fread(out.pcm.data(), 1, csz, f) != csz) {
                ok = false;
                break;
            }
            have_data = true;
        } else {
            if (std::fseek(f, static_cast<long>(csz), SEEK_CUR) != 0)
                break;
        }
        if (csz & 1u)
            std::fseek(f, 1, SEEK_CUR);
    }
    std::fclose(f);
    return ok && have_fmt && have_data;
}

class MusicPlayer {
    using XAudio2CreateFn = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);

    struct LoadReq {
        uint64_t gen = 0;
        std::wstring intro_path;
        std::wstring loop_path;
        bool should_loop = true;
    };

    std::mutex mtx_;
    std::mutex req_mtx_;
    HANDLE req_ev_ = nullptr;
    HANDLE loader_thread_ = nullptr;
    bool stop_loader_ = false;
    bool has_req_ = false;
    bool stop_voice_req_ = false;
    uint64_t stop_gen_ = 0;
    LoadReq pending_req_{};
    std::atomic<uint64_t> latest_gen_{0};

    HMODULE dll_ = nullptr;
    IXAudio2* xa_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    IXAudio2SourceVoice* voice_ = nullptr;
    WavData intro_{};
    WavData loop_{};
    bool has_intro_ = false;
    bool has_loop_ = false;
    bool pending_loop_switch_ = false;
    bool should_loop_ = true;
    bool paused_ = false;
    uint64_t active_gen_ = 0;
    float vol_ = 0.55f;

    static DWORD WINAPI loader_proc(LPVOID param)
    {
        static_cast<MusicPlayer*>(param)->loader_loop();
        return 0;
    }

    void loader_loop()
    {
        for (;;) {
            WaitForSingleObject(req_ev_, INFINITE);
            for (;;) {
                bool do_stop_voice = false;
                uint64_t sgen = 0;
                LoadReq req{};
                {
                    std::unique_lock lk(req_mtx_);
                    if (stop_loader_)
                        return;
                    if (stop_voice_req_) {
                        stop_voice_req_ = false;
                        do_stop_voice = true;
                        sgen = stop_gen_;
                    } else if (!has_req_) {
                        break;
                    } else {
                        req = std::move(pending_req_);
                        has_req_ = false;
                    }
                }
                if (do_stop_voice) {
                    if (sgen != latest_gen_.load(std::memory_order_acquire))
                        continue;
                    std::unique_lock lock(mtx_);
                    if (sgen != latest_gen_.load(std::memory_order_acquire))
                        continue;
                    stop_voice_locked();
                    paused_ = false;
                    continue;
                }
                if (req.gen != latest_gen_.load(std::memory_order_acquire))
                    continue;
                // Disk I/O runs completely off the game tick thread with zero locks held
                WavData in_w{}, lp_w{};
                const bool hi = !req.intro_path.empty() && load_wav_file(req.intro_path, in_w);
                if (req.gen != latest_gen_.load(std::memory_order_acquire))
                    continue;
                const bool hl = !req.loop_path.empty() && load_wav_file(req.loop_path, lp_w);
                if (req.gen != latest_gen_.load(std::memory_order_acquire))
                    continue;
                if (!hi && !hl)
                    continue;

                std::unique_lock lock(mtx_);
                if (req.gen != latest_gen_.load(std::memory_order_acquire))
                    continue;
                stop_voice_locked();
                if (!ensure_init_locked())
                    continue;
                intro_ = std::move(in_w);
                loop_ = std::move(lp_w);
                has_intro_ = hi;
                has_loop_ = hl;
                should_loop_ = req.should_loop;
                // Respect any set_paused() / set_volume() calls that arrived while loading
                const WAVEFORMATEX& first_fmt = hi ? intro_.fmt : loop_.fmt;
                if (FAILED(xa_->CreateSourceVoice(&voice_, &first_fmt)) || !voice_) {
                    stop_voice_locked();
                    continue;
                }
                voice_->SetVolume(vol_);
                active_gen_ = req.gen;
                if (hi) {
                    XAUDIO2_BUFFER b{};
                    b.AudioBytes = static_cast<UINT32>(intro_.pcm.size());
                    b.pAudioData = intro_.pcm.data();
                    b.Flags = hl ? 0u : XAUDIO2_END_OF_STREAM;
                    if (!hl && should_loop_)
                        b.LoopCount = XAUDIO2_LOOP_INFINITE;
                    voice_->SubmitSourceBuffer(&b);
                    if (hl) {
                        if (same_fmt(intro_.fmt, loop_.fmt)) {
                            XAUDIO2_BUFFER lb{};
                            lb.AudioBytes = static_cast<UINT32>(loop_.pcm.size());
                            lb.pAudioData = loop_.pcm.data();
                            lb.LoopCount = should_loop_ ? XAUDIO2_LOOP_INFINITE : 0u;
                            lb.Flags = should_loop_ ? 0u : XAUDIO2_END_OF_STREAM;
                            voice_->SubmitSourceBuffer(&lb);
                        } else {
                            pending_loop_switch_ = true;
                        }
                    }
                } else {
                    XAUDIO2_BUFFER lb{};
                    lb.AudioBytes = static_cast<UINT32>(loop_.pcm.size());
                    lb.pAudioData = loop_.pcm.data();
                    lb.LoopCount = should_loop_ ? XAUDIO2_LOOP_INFINITE : 0u;
                    lb.Flags = should_loop_ ? 0u : XAUDIO2_END_OF_STREAM;
                    voice_->SubmitSourceBuffer(&lb);
                }
                if (!paused_)
                    voice_->Start(0);
            }
        }
    }

    void ensure_loader_started()
    {
        std::unique_lock lk(req_mtx_);
        if (!req_ev_)
            req_ev_ = CreateEventW(nullptr, FALSE, FALSE, nullptr);
        if (!loader_thread_ && req_ev_) {
            stop_loader_ = false;
            loader_thread_ = CreateThread(nullptr, 0, &MusicPlayer::loader_proc, this, 0, nullptr);
        }
    }

    bool ensure_init_locked()
    {
        if (xa_ && master_)
            return true;
        if (!dll_) {
            dll_ = LoadLibraryW(L"xaudio2_9.dll");
            if (!dll_)
                dll_ = LoadLibraryW(L"xaudio2_8.dll");
            if (!dll_)
                return false;
        }
        auto fn = reinterpret_cast<XAudio2CreateFn>(GetProcAddress(dll_, "XAudio2Create"));
        if (!fn)
            return false;
        if (FAILED(fn(&xa_, 0, XAUDIO2_DEFAULT_PROCESSOR)) || !xa_)
            return false;
        if (FAILED(xa_->CreateMasteringVoice(&master_)) || !master_) {
            xa_->Release();
            xa_ = nullptr;
            return false;
        }
        return true;
    }

    void stop_voice_locked()
    {
        if (voice_) {
            voice_->Stop(0);
            voice_->FlushSourceBuffers();
            voice_->DestroyVoice();
            voice_ = nullptr;
        }
        intro_ = {};
        loop_ = {};
        has_intro_ = false;
        has_loop_ = false;
        pending_loop_switch_ = false;
        active_gen_ = 0;
    }

    static bool same_fmt(const WAVEFORMATEX& a, const WAVEFORMATEX& b)
    {
        return a.wFormatTag == b.wFormatTag && a.nChannels == b.nChannels &&
               a.nSamplesPerSec == b.nSamplesPerSec && a.wBitsPerSample == b.wBitsPerSample;
    }

public:
    bool available()
    {
        std::unique_lock lock(mtx_);
        const bool ok = ensure_init_locked();
        lock.unlock();
        if (ok)
            ensure_loader_started();
        return ok;
    }

    bool play(const std::wstring& intro_path, const std::wstring& loop_path, bool should_loop, float vol, bool start_paused)
    {
        if (intro_path.empty() && loop_path.empty())
            return false;
        ensure_loader_started();
        const uint64_t gen = latest_gen_.fetch_add(1u, std::memory_order_acq_rel) + 1u;
        {
            std::unique_lock lock(mtx_);
            if (!ensure_init_locked())
                return false;
            if (voice_)
                voice_->Stop(0);
            paused_ = start_paused;
            vol_ = std::fmax(0.0f, std::fmin(2.5f, vol));
        }
        {
            std::unique_lock lk(req_mtx_);
            pending_req_ = {gen, intro_path, loop_path, should_loop};
            has_req_ = true;
            stop_voice_req_ = false;
        }
        if (req_ev_)
            SetEvent(req_ev_);
        return true;
    }

    void stop()
    {
        const uint64_t gen = latest_gen_.fetch_add(1u, std::memory_order_acq_rel) + 1u;
        {
            // Immediate non-blocking silence if uncontended; DestroyVoice runs off-thread in loader_loop()
            std::unique_lock lock(mtx_, std::try_to_lock);
            if (lock.owns_lock()) {
                if (voice_)
                    voice_->Stop(0);
                pending_loop_switch_ = false;
                active_gen_ = 0;
                paused_ = false;
            }
        }
        {
            std::unique_lock lk(req_mtx_);
            has_req_ = false;
            stop_voice_req_ = true;
            stop_gen_ = gen;
        }
        if (req_ev_)
            SetEvent(req_ev_);
    }

    void set_volume(float vol)
    {
        std::unique_lock lock(mtx_);
        vol_ = std::fmax(0.0f, std::fmin(2.5f, vol));
        if (voice_)
            voice_->SetVolume(vol_);
    }

    void set_paused(bool p)
    {
        std::unique_lock lock(mtx_);
        if (paused_ == p)
            return;
        paused_ = p;
        if (!voice_)
            return;
        if (p)
            voice_->Stop(0);
        else
            voice_->Start(0);
    }

    void tick()
    {
        std::unique_lock lock(mtx_, std::try_to_lock);
        if (!lock.owns_lock() || !voice_ || !pending_loop_switch_ || paused_)
            return;
        if (active_gen_ != latest_gen_.load(std::memory_order_acquire))
            return;
        XAUDIO2_VOICE_STATE st{};
        voice_->GetState(&st, XAUDIO2_VOICE_NOSAMPLESPLAYED);
        if (st.BuffersQueued == 0) {
            pending_loop_switch_ = false;
            voice_->Stop(0);
            voice_->DestroyVoice();
            voice_ = nullptr;
            if (has_loop_ && SUCCEEDED(xa_->CreateSourceVoice(&voice_, &loop_.fmt)) && voice_) {
                voice_->SetVolume(vol_);
                XAUDIO2_BUFFER lb{};
                lb.AudioBytes = static_cast<UINT32>(loop_.pcm.size());
                lb.pAudioData = loop_.pcm.data();
                lb.LoopCount = should_loop_ ? XAUDIO2_LOOP_INFINITE : 0u;
                lb.Flags = should_loop_ ? 0u : XAUDIO2_END_OF_STREAM;
                voice_->SubmitSourceBuffer(&lb);
                if (!paused_)
                    voice_->Start(0);
            }
        }
    }

    void shutdown()
    {
        latest_gen_.fetch_add(1u, std::memory_order_acq_rel);
        {
            std::unique_lock lk(req_mtx_);
            stop_loader_ = true;
            has_req_ = false;
            stop_voice_req_ = false;
        }
        if (req_ev_)
            SetEvent(req_ev_);
        if (loader_thread_) {
            WaitForSingleObject(loader_thread_, 1000);
            CloseHandle(loader_thread_);
            loader_thread_ = nullptr;
        }
        if (req_ev_) {
            CloseHandle(req_ev_);
            req_ev_ = nullptr;
        }
        std::unique_lock lock(mtx_);
        stop_voice_locked();
        if (master_) {
            master_->DestroyVoice();
            master_ = nullptr;
        }
        if (xa_) {
            xa_->Release();
            xa_ = nullptr;
        }
        if (dll_) {
            FreeLibrary(dll_);
            dll_ = nullptr;
        }
    }
};

MusicPlayer g_music;

Plugin g;

double now_s()
{
    static LARGE_INTEGER freq = [] {
        LARGE_INTEGER f;
        QueryPerformanceFrequency(&f);
        return f;
    }();
    LARGE_INTEGER c;
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) / static_cast<double>(freq.QuadPart);
}

double anim_now_s()
{
    if (g.paused.load(std::memory_order_acquire))
        return g.pause_start.load(std::memory_order_relaxed) - g.pause_accum.load(std::memory_order_relaxed);
    return now_s() - g.pause_accum.load(std::memory_order_acquire);
}

void plog(vise_log_level_t lvl, const char* fmt, ...);

void set_game_paused(bool want, uint32_t reason_bits = 0)
{
    std::unique_lock lock(g.pause_mtx);
    const bool cur = g.paused.load(std::memory_order_relaxed);
    if (cur == want)
        return;
    const double t = now_s();
    if (want) {
        g.pause_start.store(t, std::memory_order_relaxed);
        g.last_pause_flags.store(reason_bits, std::memory_order_relaxed);
        g.paused.store(true, std::memory_order_release);
        g_music.set_paused(true);
    } else {
        const double dt = std::fmax(0.0, t - g.pause_start.load(std::memory_order_relaxed));
        g.pause_accum.store(g.pause_accum.load(std::memory_order_relaxed) + dt, std::memory_order_release);
        g.paused.store(false, std::memory_order_release);
        g_music.set_paused(false);
        g.last_resume_dt.store(dt, std::memory_order_release);
    }
}

void update_effective_pause(uint32_t reason_bits = 0)
{
    const bool want = g.luau_paused.load(std::memory_order_acquire) || g.engine_paused.load(std::memory_order_acquire);
    set_game_paused(want, reason_bits);
}

uint32_t seh_read_engine_pause(uint64_t base, bool timer_ok, bool aud_ok)
{
    __try {
        uint32_t bits = 0;
        if (timer_ok) {
            if (*reinterpret_cast<const volatile uint8_t*>(base + kPauseTimerFlagRva) != 0)
                bits |= 0x1u;
            if (*reinterpret_cast<const volatile uint8_t*>(base + kPauseUserFlagRva) != 0)
                bits |= 0x2u;
            if (*reinterpret_cast<const volatile uint8_t*>(base + kPauseSysFlagRva) != 0)
                bits |= 0x4u;
        }
        if (aud_ok) {
            const uintptr_t aud = *reinterpret_cast<const volatile uintptr_t*>(base + kAudioEnginePtrRva);
            if (aud >= 0x10000u && aud < 0x00007FFFFFFFFFFFull) {
                const uint8_t active = *reinterpret_cast<const volatile uint8_t*>(aud + 0x08u);
                if (active == 1) {
                    const uint32_t mask = *reinterpret_cast<const volatile uint32_t*>(aud + 0x0Cu);
                    if ((mask & 0x0Cu) != 0)
                        bits |= ((mask & 0xFFu) << 8);
                }
            }
        }
        return bits;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

void poll_engine_pause()
{
    if (!g.base || (!g.pause_flags_ready && !g.audio_pause_ready))
        return;
    const uint32_t bits = seh_read_engine_pause(g.base, g.pause_flags_ready, g.audio_pause_ready);
    const bool p = (bits != 0);
    if (p != g.engine_paused.load(std::memory_order_relaxed)) {
        g.engine_paused.store(p, std::memory_order_release);
        update_effective_pause(bits);
    }
}

DWORD WINAPI pause_thread_proc(LPVOID)
{
    while (!g.pause_stop.load(std::memory_order_acquire)) {
        poll_engine_pause();
        if (!g.paused.load(std::memory_order_acquire))
            g_music.tick();
        Sleep(8);
    }
    return 0;
}

void plog(vise_log_level_t lvl, const char* fmt, ...)
{
    char line[512];
    va_list ap;
    va_start(ap, fmt);
    std::vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    if (g_log_fn)
        g_log_fn(lvl, line);
}

// ---- guarded game memory access (no C++ objects in these functions: SEH) -------------------------

bool is_valid_ptr(const void* p)
{
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a >= 0x10000u && a < 0x00007FFFFFFFFFFFull;
}

bool is_valid_frame_ptr(const void* p)
{
    const uintptr_t a = reinterpret_cast<uintptr_t>(p);
    return a >= 0x10000u && a < 0x00007FFFFFFFFFFFull && (a & 0xFu) == 0;
}

// Exact hash used by game function 0x144E2AC50 (inside 0x144E2ABB0) to verify that a cached
// rec_holder at owner+0x88 matches (frame_desc->0x28, skel_state->0x1B8).
uint64_t rec_holder_sig(uint64_t frame_desc_sig, uint64_t skel_data_sig)
{
    constexpr uint64_t kMul = 0x9DDFEA08EB382D69ull;
    uint64_t a = (frame_desc_sig + 0x651E95C4D06FBFB1ull) ^ skel_data_sig;
    a *= kMul;
    const uint64_t b = skel_data_sig ^ a;
    a = ((a >> 47) ^ b) * kMul;
    return ((a >> 47) ^ a) * kMul;
}

void* seh_handle_to_entity(HandleToEntityFn* fn, const uint8_t handle[16])
{
    __try {
        return fn ? fn(handle) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

void* seh_ped_skeleton(PedSkeletonFn* fn, void* ped)
{
    __try {
        return (fn && is_valid_ptr(ped)) ? fn(ped) : nullptr;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return nullptr;
    }
}

int seh_bone_index(BoneIndexFn* fn, void* ped, uint32_t tag)
{
    __try {
        return (fn && is_valid_ptr(ped)) ? fn(ped, tag) : -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

bool seh_entity_to_handle(EntityToHandleFn* fn, void* ped, uint8_t out_handle[16])
{
    __try {
        std::memset(out_handle, 0, 16);
        if (!fn || !is_valid_ptr(ped))
            return false;
        fn(ped, out_handle, 2);
        uint64_t lo = 0, hi = 0;
        std::memcpy(&lo, out_handle, 8);
        std::memcpy(&hi, out_handle + 8, 8);
        return lo != 0 || hi != 0;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

struct alignas(16) GridHit {
    const uint8_t* node;
    float dist_sq;
    uint32_t pad;
};
static_assert(sizeof(GridHit) == 16, "GridHit must be 16 bytes");

int seh_query_ped_grid(uint64_t base, QueryPedGridFn* query_fn, float cx, float cy, float cz, float radius,
                       void** out_peds, float* out_d2, int max_peds)
{
    __try {
        if (!query_fn || max_peds <= 0)
            return 0;
        void* grid = *reinterpret_cast<void* const*>(base + kPedSpatialGridPtrRva);
        if (!is_valid_ptr(grid))
            return 0;
        alignas(16) float center[4] = {cx, cy, cz, 0.0f};
        alignas(16) GridHit hits[1024]{};
        int n = query_fn(grid, center, radius, hits, 1024, 0);
        if (n <= 0)
            return 0;
        if (n > 1024)
            n = 1024;
        int count = 0;
        for (int i = 0; i < n && count < max_peds; ++i) {
            const uint8_t* node = hits[i].node;
            if (!is_valid_ptr(node))
                continue;
            const uint64_t raw = *reinterpret_cast<const uint64_t*>(node - 0x20);
            void* ped = reinterpret_cast<void*>(raw & ~0xFull);
            if (!is_valid_ptr(ped))
                continue;
            out_peds[count] = ped;
            out_d2[count] = hits[i].dist_sq;
            ++count;
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

int seh_scan_entity_ped_pool(uint64_t base, void* player_ped, void** out_peds, int max_peds)
{
    __try {
        if (!is_valid_ptr(player_ped) || max_peds <= 0)
            return 0;
        const uint32_t player_id = *reinterpret_cast<const uint32_t*>(static_cast<const uint8_t*>(player_ped) + 0x9C);
        const uint32_t player_slot = player_id & 0x1FFFFu;
        const uint32_t pool_idx = (player_id >> 17) & 0x1Fu;
        const uint8_t* const* pools = reinterpret_cast<const uint8_t* const*>(base + kEntityPoolsRva);
        const uint8_t* pool = pools[pool_idx];
        if (!is_valid_ptr(pool))
            return 0;
        const uint8_t* storage = *reinterpret_cast<const uint8_t* const*>(pool + 0x00);
        const uint32_t elem_size = *reinterpret_cast<const uint32_t*>(pool + 0x08);
        const uint32_t cap = *reinterpret_cast<const uint32_t*>(pool + 0x0C);
        const uint32_t* flags = *reinterpret_cast<const uint32_t* const*>(pool + 0x28);
        const uint32_t alive_mask = *reinterpret_cast<const uint32_t*>(pool + 0x30);
        if (!is_valid_ptr(storage) || !is_valid_ptr(flags) || elem_size < 0x100u || elem_size > 65536u || cap == 0 ||
            cap > 4096u || player_slot >= cap)
            return 0;
        // Exact self-verification: player_ped must match storage[player_slot]
        if (storage + static_cast<size_t>(player_slot) * elem_size != static_cast<const uint8_t*>(player_ped))
            return 0;
        int count = 0;
        for (uint32_t i = 0; i < cap && count < max_peds; ++i) {
            const uint32_t fl = flags[i];
            if ((fl & alive_mask) != alive_mask)
                continue;
            const uint8_t* ped = storage + static_cast<size_t>(i) * elem_size;
            const uint32_t eid = *reinterpret_cast<const uint32_t*>(ped + 0x9C);
            if ((eid & 0x1FFFFu) != i || ((eid >> 17) & 0x1Fu) != pool_idx)
                continue;
            if ((eid >> 22) != ((fl >> 17) & 0x3FFu))
                continue;
            out_peds[count++] = const_cast<uint8_t*>(ped);
        }
        return count;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return 0;
    }
}

bool seh_fast_pose_extract(const void* job, void** out_state, float** out_frame, uint8_t** out_records, int* out_fast_n)
{
    __try {
        const auto* j = static_cast<const uint8_t*>(job);
        if (!is_valid_ptr(j))
            return false;
        float* frame = *reinterpret_cast<float* const*>(j + 0x28);
        void* state = *reinterpret_cast<void* const*>(j + 0x30);
        uint8_t* records = *reinterpret_cast<uint8_t* const*>(j + 0x38);
        if (!is_valid_frame_ptr(frame) || !is_valid_ptr(state) || !is_valid_ptr(records))
            return false;
        const int fast_n = *reinterpret_cast<const int32_t*>(static_cast<const uint8_t*>(state) + 0x1D4);
        if (fast_n <= 0 || fast_n > kMaxBones)
            return false;
        *out_state = state;
        *out_frame = frame;
        *out_records = records;
        *out_fast_n = fast_n;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

int seh_bone_count(const uint8_t* state)
{
    __try {
        if (!is_valid_ptr(state))
            return -1;
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        if (groups == 0 || groups > 64)
            return -1;
        int n = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp))
                return -1;
            n += *reinterpret_cast<const uint16_t*>(grp + 0x6C);
        }
        return n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

// 1.0.62: snapshot prefix groups covering [0..max_bone_needed] and check invariance without
// assuming trailing dynamic weapon/prop bone counts stay fixed (e.g. 902 <-> 904).
int seh_read_prefix(const uint8_t* state, int max_bone_needed, Active::SkelPrefixGrp* out, int out_cap,
                    int* out_total, int* out_covered, int* out_grp0_cnt)
{
    __try {
        if (!is_valid_ptr(state))
            return -1;
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        if (groups == 0 || groups > 64)
            return -1;
        int total = 0, used = 0, covered = 0, g0 = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp))
                return -1;
            const uint16_t cnt = *reinterpret_cast<const uint16_t*>(grp + 0x6C);
            if (gi == 0)
                g0 = cnt;
            if (max_bone_needed < 0 || total <= max_bone_needed) {
                if (out && used >= out_cap)
                    return -1;
                if (out)
                    out[used] = {grp, cnt};
                ++used;
                covered += cnt;
            }
            total += cnt;
        }
        if (out_total)
            *out_total = total;
        if (out_covered)
            *out_covered = covered;
        if (out_grp0_cnt)
            *out_grp0_cnt = g0;
        return used;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -2;
    }
}

bool seh_check_prefix(const uint8_t* state, const Active::SkelPrefixGrp* exp, int exp_cnt, int min_bones,
                      int* out_cur_bc)
{
    __try {
        if (!is_valid_ptr(state) || exp_cnt <= 0)
            return false;
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        if (groups < static_cast<uint32_t>(exp_cnt) || groups > 64)
            return false;
        int total = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp))
                return false;
            const uint16_t cnt = *reinterpret_cast<const uint16_t*>(grp + 0x6C);
            if (gi < static_cast<uint32_t>(exp_cnt) && (grp != exp[gi].ptr || cnt != exp[gi].cnt))
                return false;
            total += cnt;
        }
        if (out_cur_bc)
            *out_cur_bc = total;
        return total >= min_bones;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// Reads crBoneData name (def+0x30) for bone index b in group 0; returns 1=muscle helper (MH_/BM_/RB_),
// 0=other valid named bone, -1=name unreadable.
int seh_classify_helper_bone(const uint8_t* state, int b, char* out_name, int out_cap, uint32_t* out_hash)
{
    __try {
        if (!is_valid_ptr(state) || b < 0)
            return -1;
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        if (groups == 0 || groups > 64)
            return -1;
        int base = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp))
                return -1;
            const int cnt = *reinterpret_cast<const uint16_t*>(grp + 0x6C);
            if (b < base + cnt) {
                const uint8_t* def = *reinterpret_cast<uint8_t* const*>(grp + 0x28);
                if (!is_valid_ptr(def))
                    return -1;
                const uint8_t* rec = def + 0x50 * (b - base);
                if (out_hash)
                    *out_hash = *reinterpret_cast<const uint32_t*>(rec + 0x1C);
                const char* nm = *reinterpret_cast<const char* const*>(rec + 0x30);
                if (!is_valid_ptr(nm))
                    return -1;
                int k = 0;
                while (k < 63 && nm[k] >= 0x20 && nm[k] <= 0x7E) {
                    if (out_name && k < out_cap - 1)
                        out_name[k] = nm[k];
                    ++k;
                }
                if (out_name && out_cap > 0)
                    out_name[k < out_cap ? k : out_cap - 1] = '\0';
                if (k < 3)
                    return -1;
                const bool ok_pfx = (nm[0] == 'M' && nm[1] == 'H' && nm[2] == '_') ||
                                    (nm[0] == 'B' && nm[1] == 'M' && nm[2] == '_') ||
                                    (nm[0] == 'R' && nm[1] == 'B' && nm[2] == '_');
                return ok_pfx ? 1 : 0;
            }
            base += cnt;
        }
        return -1;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return -1;
    }
}

int compute_used_max_bone(const Active& a)
{
    int mx = 0;
    for (int b : a.rt.write)
        if (b > mx) mx = b;
    for (int b : a.chosen_pos)
        if (b > mx) mx = b;
    for (int s = 0; s < 2; ++s) {
        if (a.rb_arm[s] > mx) mx = a.rb_arm[s];
        if (a.rb_fore[s] > mx) mx = a.rb_fore[s];
    }
    for (int b : a.arm_helpers)
        if (b > mx) mx = b;
    return mx;
}

// Reads eval_pose's slot table (*state + posed*0x60 + 0x30) bounds-safely up to mask_n.
bool seh_bone_posed_mask(const uint8_t* state, int n, int mask_n, uint8_t* out_mask)
{
    __try {
        if (!is_valid_ptr(state) || n <= 0 || mask_n <= 0)
            return false;
        const uint8_t* base = *reinterpret_cast<uint8_t* const*>(state);
        if (!is_valid_ptr(base))
            return false;
        const uint32_t posed = *reinterpret_cast<const uint32_t*>(state + 0x1D8);
        if (posed == 0 || posed > static_cast<uint32_t>(kMaxBones))
            return false;
        const auto* slots = reinterpret_cast<const int16_t*>(base + static_cast<size_t>(posed) * 0x60u + 0x30u);
        const int lim = (mask_n < n) ? mask_n : n;
        for (int b = 0; b < lim; ++b)
            out_mask[b] = (slots[b] != -1) ? 1u : 0u;
        for (int b = lim; b < n; ++b)
            out_mask[b] = 0u;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// bind pose: per bone, rotation (float4) at +0x00 and position at +0x10 of a 0x50-byte record
bool seh_read_bind(const uint8_t* state, int n, float* rot4, float* pos3, float* scl4, int* parent, ParentOfFn* parent_of)
{
    __try {
        const uint32_t groups = *reinterpret_cast<const uint32_t*>(state + 0x14);
        int b = 0;
        for (uint32_t gi = 0; gi < groups; ++gi) {
            const uint8_t* grp = *reinterpret_cast<uint8_t* const*>(state + 0x18 + 8 * gi);
            if (!is_valid_ptr(grp))
                return false;
            const int cnt = *reinterpret_cast<const uint16_t*>(grp + 0x6C);
            const uint8_t* def = *reinterpret_cast<uint8_t* const*>(grp + 0x28);
            if (cnt > 0 && !is_valid_ptr(def))
                return false;
            for (int i = 0; i < cnt && b < n; ++i, ++b) {
                const float* r = reinterpret_cast<const float*>(def + 0x50 * i);
                std::memcpy(rot4 + 4 * b, r, 16);
                std::memcpy(pos3 + 3 * b, r + 4, 12);
                if (scl4)
                    std::memcpy(scl4 + 4 * b, r + 8, 16);
            }
        }
        for (int i = 0; i < n; ++i)
            parent[i] = parent_of(const_cast<uint8_t*>(state), i);
        return b == n;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// u16 rotation / position channel indices of the bones; returns false on a fault
bool seh_read_records(const uint8_t* records, int n, const int* bones, int count, int which, int* out)
{
    __try {
        for (int i = 0; i < count; ++i) {
            const int b = bones[i];
            out[i] = (b >= 0 && b < n) ? *reinterpret_cast<const uint16_t*>(records + 12 * b + which) : 0xFFFF;
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// how many bones of the skeleton read each of `idx` (channel offset `which`: 0 = pos, 2 = rot)
bool seh_count_channel_readers(const uint8_t* records, int n, int which, const int* idx, int count, int* readers)
{
    __try {
        for (int i = 0; i < count; ++i)
            readers[i] = 0;
        for (int b = 0; b < n; ++b) {
            const int r = *reinterpret_cast<const uint16_t*>(records + 12 * b + which) & 0x7FFF;
            for (int i = 0; i < count; ++i)
                if (idx[i] == r)
                    ++readers[i];
        }
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_read_channel(const float* frame, int idx, size_t frame_bytes, const float* bind, float* out, int n)
{
    __try {
        if (!is_valid_frame_ptr(frame) || idx < 0 || (idx & 3) != 0 || idx >= 0x7FFC)
            return false;
        if (frame_bytes > 0 && (static_cast<size_t>(idx) + 4u) * 4u > frame_bytes)
            return false;
        const float* ch = frame + idx;
        uint32_t bits[4];
        std::memcpy(bits, ch, 16);
        const bool use_default = (bits[0] & bits[1] & bits[2] & bits[3]) == 0xFFFFFFFFu;
        const float* src = use_default ? bind : ch;
        for (int k = 0; k < n; ++k)
            out[k] = src[k];
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_job_extract(const void* job, uint64_t base, PassKind pass, void** out_state, float** out_frame,
                     uint8_t** out_records, int* out_rec_count, size_t* out_frame_bytes,
                     bool* out_d2_4, bool* out_sig_miss, void** out_solver = nullptr)
{
    __try {
        if (out_d2_4)
            *out_d2_4 = false;
        if (out_sig_miss)
            *out_sig_miss = false;
        if (out_solver)
            *out_solver = nullptr;
        const auto* j = static_cast<const uint8_t*>(job);
        if (!is_valid_ptr(j))
            return false;
        if (pass == kPassCloth && out_solver) {
            void* sv = *reinterpret_cast<void* const*>(j + 0x40);
            if (is_valid_ptr(sv))
                *out_solver = sv;
        }
        float* frame = *reinterpret_cast<float* const*>(j + 0x28);
        if (!is_valid_frame_ptr(frame))
            return false;
        const size_t owner_off = (pass == kPassCloth) ? 0x38u : 0x30u;
        const uint8_t* owner = *reinterpret_cast<const uint8_t* const*>(j + owner_off);
        if (!is_valid_ptr(owner))
            return false;
        const uint8_t* frame_desc = nullptr;
        size_t frame_bytes = 0;
        if (pass == kPassCloth) {
            if (out_d2_4 && owner[0xD2] == 4u)
                *out_d2_4 = true;
            frame_desc = *reinterpret_cast<const uint8_t* const*>(j + 0x30);
            if (!is_valid_ptr(frame_desc))
                return false;
            frame_bytes = *reinterpret_cast<const uint32_t*>(frame_desc + 0x34);
        } else {
            frame_desc = owner + 8;
            frame_bytes = *reinterpret_cast<const uint16_t*>(frame_desc + 0x34);
        }
        if (frame_bytes < 16u || frame_bytes > 0x100000u)
            return false;
        const uint8_t* comp_container = *reinterpret_cast<const uint8_t* const*>(owner + 0x98);
        if (!is_valid_ptr(comp_container))
            return false;
        const uint8_t skel_comp_id = *reinterpret_cast<const uint8_t*>(base + kSkelCompIdxRva);
        const uint8_t slot_idx = comp_container[0xC0 + skel_comp_id];
        if (slot_idx == 0xFFu)
            return false;
        const uint8_t* skel_comp =
            *reinterpret_cast<const uint8_t* const*>(comp_container + 0x10 + static_cast<size_t>(slot_idx) * 8);
        if (!is_valid_ptr(skel_comp))
            return false;
        void* state = *reinterpret_cast<void* const*>(skel_comp + 0x60);
        if (!is_valid_ptr(state))
            return false;
        *out_state = state;
        const uint8_t* rec_holder = *reinterpret_cast<const uint8_t* const*>(owner + 0x88);
        if (!is_valid_ptr(rec_holder))
            return false;
        // Verify cached rec_holder matches THIS exact frame_desc and skeleton state (as in 0x144E2ABB0).
        // If stale (e.g. LOD/frame_desc changed before the job updated owner+0x88), skip safely.
        const uint64_t f_sig = *reinterpret_cast<const uint64_t*>(frame_desc + 0x28);
        const uint64_t s_sig = *reinterpret_cast<const uint64_t*>(static_cast<const uint8_t*>(state) + 0x1B8);
        const uint64_t expected = rec_holder_sig(f_sig, s_sig);
        if (*reinterpret_cast<const uint64_t*>(rec_holder) != expected) {
            if (out_sig_miss)
                *out_sig_miss = true;
            return false;
        }
        const uint32_t rec_bytes = *reinterpret_cast<const uint32_t*>(rec_holder + 0x18);
        const int rec_count = static_cast<int>(rec_bytes / 12u);
        if (rec_count <= 0 || rec_count > kMaxBones)
            return false;
        *out_frame = frame;
        *out_records = const_cast<uint8_t*>(rec_holder + 0x20);
        *out_rec_count = rec_count;
        *out_frame_bytes = frame_bytes;
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_solver_reset_begin(void* solver, bool* out_had_bit)
{
    __try {
        if (out_had_bit)
            *out_had_bit = false;
        auto* s = static_cast<uint8_t*>(solver);
        if (!is_valid_ptr(s))
            return false;
        // Verified at 0x048B0631 / 0x0429CDBA / 0x042A59DF / 0x02B9FBC0:
        // [s+0x60] is the expression/cloth stream; [s+0x207] bit 0x10 triggers GTA VI's built-in
        // reset of all cloth/jiggle/spring solvers (0x90/0xC0/0xD0/0x128) to the current pose.
        if (!is_valid_ptr(*reinterpret_cast<void* const*>(s + 0x60)))
            return false;
        const uint8_t cur = s[0x207];
        if (out_had_bit)
            *out_had_bit = (cur & 0x10u) != 0;
        s[0x207] = static_cast<uint8_t>(cur | 0x10u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void seh_solver_reset_end(void* solver, bool had_bit)
{
    if (had_bit)
        return;
    __try {
        auto* s = static_cast<uint8_t*>(solver);
        if (is_valid_ptr(s))
            s[0x207] = static_cast<uint8_t>(s[0x207] & ~0x10u);
    } __except (EXCEPTION_EXECUTE_HANDLER) {
    }
}

bool seh_read_raw16(const float* frame, int idx, size_t frame_bytes, uint32_t out[4])
{
    __try {
        if (!is_valid_frame_ptr(frame) || idx < 0 || (idx & 3) != 0 || idx >= 0x7FFC)
            return false;
        if (frame_bytes > 0 && (static_cast<size_t>(idx) + 4u) * 4u > frame_bytes)
            return false;
        std::memcpy(out, frame + idx, 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

bool seh_blend_channel(float* frame, int idx, size_t frame_bytes, const float* bind, const float* ours, float w, int n,
                       uint32_t* out_written_bits = nullptr)
{
    __try {
        if (!is_valid_frame_ptr(frame) || idx < 0 || (idx & 3) != 0 || idx >= 0x7FFC)
            return false;
        if (frame_bytes > 0 && (static_cast<size_t>(idx) + 4u) * 4u > frame_bytes)
            return false;
        float* ch = frame + idx;
        uint32_t bits[4];
        std::memcpy(bits, ch, 16);
        const bool use_default = (bits[0] & bits[1] & bits[2] & bits[3]) == 0xFFFFFFFFu;
        float orig[4];
        std::memcpy(orig, use_default ? bind : ch, 16);
        if (n == 4) {
            const Q bq{bind[0], bind[1], bind[2], bind[3]};
            Q target{ours[0], ours[1], ours[2], ours[3]};
            if (qdot(target, bq) < 0.0f)
                target = {-target.x, -target.y, -target.z, -target.w};
            Q q;
            if (w >= 0.999f) {
                q = target;
            } else {
                q = slerp(Q{orig[0], orig[1], orig[2], orig[3]}, target, w);
                if (qdot(q, bq) < 0.0f)
                    q = {-q.x, -q.y, -q.z, -q.w};
            }
            ch[0] = q.x;
            ch[1] = q.y;
            ch[2] = q.z;
            ch[3] = q.w;
        } else {
            for (int k = 0; k < 3; ++k)
                ch[k] = orig[k] + (ours[k] - orig[k]) * w;
            if (use_default)
                ch[3] = bind[3];
        }
        if (out_written_bits)
            std::memcpy(out_written_bits, ch, 16);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

// ---- pose thread ---------------------------------------------------------------------------------

bool prepare(Active& a, const float* frame, const uint8_t* records, int fast_n)
{
    const auto* st = static_cast<const uint8_t*>(a.state);
    const int n = seh_bone_count(st);
    if (n <= 0 || n > kMaxBones) {
        a.note = "could not read the skeleton (bone count " + std::to_string(n) + ")";
        return false;
    }
    std::vector<float> rot(4 * n), pos(3 * n), scl(4 * n);
    std::vector<int> parent(n);
    if (!seh_read_bind(st, n, rot.data(), pos.data(), scl.data(), parent.data(), g.parent_of)) {
        a.note = "could not read the bind pose";
        return false;
    }
    a.skel.parent = parent;
    a.skel.bind_rot.resize(n);
    a.skel.bind_pos.resize(n);
    a.bind_scale.resize(n);
    for (int b = 0; b < n; ++b) {
        a.skel.bind_rot[b] = {rot[4 * b], rot[4 * b + 1], rot[4 * b + 2], rot[4 * b + 3]};
        a.skel.bind_pos[b] = {pos[3 * b], pos[3 * b + 1], pos[3 * b + 2]};
        a.bind_scale[b] = {scl[4 * b], scl[4 * b + 1], scl[4 * b + 2], scl[4 * b + 3]};
        if (parent[b] >= b) {
            a.note = "bone " + std::to_string(b) + " comes before its parent " + std::to_string(parent[b]);
            return false;
        }
    }
    a.skel.entry_bone = a.entry_bone;
    for (int& b : a.skel.entry_bone)
        if (b >= n)
            b = -1;
    a.rt.keep_game_palm = g.finger_game_palm.load(std::memory_order_relaxed);
    if (!a.rt.prepare(*a.clip, a.skel)) {
        a.note = a.rt.note;
        return false;
    }

    // Choose the best body-position bone(s) with a dedicated non-shared position track:
    // prefer SKEL_ROOT (common ancestor of Pelvis & Spine_Root, matching RAGE animations),
    // falling back to offset_bones (Pelvis / Spine_Root).
    auto has_dedicated_pos = [&](int b) -> bool {
        if (b < 0 || b >= n || !records)
            return false;
        int pidx = 0;
        if (!seh_read_records(records, n, &b, 1, 0, &pidx) || (pidx & 0x8000))
            return false;
        const int masked = pidx & 0x7FFF;
        int readers = 0;
        return seh_count_channel_readers(records, n, 0, &masked, 1, &readers) && readers == 1;
    };
    auto is_common_ancestor = [&](int cand) -> bool {
        if (cand < 0 || cand >= n)
            return false;
        for (int ob : a.rt.offset_bones)
            if (ob != cand && !a.rt.is_ancestor(a.skel, cand, ob))
                return false;
        return true;
    };

    std::vector<int> chosen_pos;
    if (a.skel_root_bone >= 0 && is_common_ancestor(a.skel_root_bone) && has_dedicated_pos(a.skel_root_bone)) {
        chosen_pos.push_back(a.skel_root_bone);
    } else {
        for (int anc = a.rt.root_bone; anc >= 0; anc = a.skel.parent[anc]) {
            if (is_common_ancestor(anc) && has_dedicated_pos(anc)) {
                chosen_pos.push_back(anc);
                break;
            }
        }
    }
    if (chosen_pos.empty()) {
        for (int ob : a.rt.offset_bones)
            if (has_dedicated_pos(ob))
                chosen_pos.push_back(ob);
    }

    // Read the ped's unmodified standing idle pose on body_chain + chosen_pos so facing direction
    // (live_basis) and foot grounding align with GTA VI's live standing idle.
    std::vector<Q> live_lrot = a.skel.bind_rot;
    std::vector<V3> live_lpos = a.skel.bind_pos;
    std::vector<uint8_t> got_rot(n, 0);
    if (is_valid_frame_ptr(frame) && is_valid_ptr(records)) {
        std::vector<uint8_t> pm(n, 1);
        if (fast_n > 0) {
            for (int b = 0; b < n; ++b)
                pm[b] = (b < fast_n) ? 1u : 0u;
        } else {
            seh_bone_posed_mask(st, n, n, pm.data());
        }
        const int rec_lim = (fast_n > 0 && fast_n < n) ? fast_n : n;
        std::vector<int> to_read = a.rt.body_chain;
        for (int b : chosen_pos)
            to_read.push_back(b);
        for (int b : to_read) {
            if (b < 0 || b >= rec_lim || !pm[b])
                continue;
            int ridx = 0, pidx = 0;
            if (seh_read_records(records, rec_lim, &b, 1, 2, &ridx) && !(ridx & 0x8000)) {
                const Q& bq = a.skel.bind_rot[b];
                const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
                float out[4]{};
                if (seh_read_channel(frame, ridx & 0x7FFF, 0, bind, out, 4)) {
                    live_lrot[b] = qnorm(Q{out[0], out[1], out[2], out[3]});
                    got_rot[b] = 1u;
                }
            }
            if (seh_read_records(records, rec_lim, &b, 1, 0, &pidx) && !(pidx & 0x8000)) {
                const V3& bp = a.skel.bind_pos[b];
                const float bind[4] = {bp.x, bp.y, bp.z, 0.0f};
                float out[3]{};
                if (seh_read_channel(frame, pidx & 0x7FFF, 0, bind, out, 3))
                    live_lpos[b] = {out[0], out[1], out[2]};
            }
        }
    }
    bool legs_complete = true;
    for (int idx_leg : {0, 1, 2, 4, 5, 6}) {
        const int lb = a.rt.leg_bones[idx_leg];
        if (lb >= 0 && lb < n && !got_rot[lb])
            legs_complete = false;
    }
    a.live_lrot = std::move(live_lrot);
    a.live_lpos = std::move(live_lpos);
    a.chosen_pos = std::move(chosen_pos);
    a.live_legs_complete = legs_complete;
    a.rt.configure_grounding(*a.clip, a.skel, a.chosen_pos, a.live_lrot, a.live_lpos, a.live_legs_complete, !a.fixed_facing);

    // Collect unwritten shoulder/arm helper subtrees strictly under the 8 arm bones
    // (Clavicles, UpperArms, Forearms, Hands). Skipping `in_write[b]` keeps all 67 posed SKEL_*
    // bones untouched, and excluding chest keeps torso/hem cloth simulation 100% live.
    a.arm_helpers.clear();
    {
        auto is_arm_anchor = [&](int p) -> bool {
            if (p < 0)
                return false;
            for (int s = 0; s < 2; ++s) {
                if (p == a.rt.arm_clav[s] || p == a.rt.arm_bones[s][0] || p == a.rt.arm_bones[s][1] || p == a.rt.arm_bones[s][2])
                    return true;
            }
            return false;
        };
        // 1.0.62: restrict arm helpers to master skeleton group 0 and muscle/roll helper prefixes
        // (MH_ / BM_ / RB_) when readable; never clamp weapon/prop/holster/IK attachment bones.
        int g0_cnt = n;
        seh_read_prefix(st, 0, nullptr, 0, nullptr, nullptr, &g0_cnt);
        const int hlp_lim = (g0_cnt > 0 && g0_cnt < n) ? g0_cnt : n;
        std::vector<uint8_t> excl_sub(n, 0);
        if (is_valid_ptr(a.ped) && g.bone_index) {
            static const uint32_t kExclTags[] = {
                joaat("PH_L_Hand"), joaat("PH_R_Hand"), joaat("IK_L_Hand"), joaat("IK_R_Hand"),
            };
            for (uint32_t tag : kExclTags) {
                const int b = seh_bone_index(g.bone_index, a.ped, tag);
                if (b >= 0 && b < n)
                    excl_sub[b] = 1u;
            }
        }
        std::vector<uint8_t> in_arm_hlp(n, 0);
        for (int b = 0; b < hlp_lim; ++b) {
            const int p = a.skel.parent[b];
            if (p >= 0 && p < n && excl_sub[p])
                excl_sub[b] = 1u;
            if (excl_sub[b] || a.rt.in_write[b])
                continue;
            if (is_arm_anchor(p) || (p >= 0 && in_arm_hlp[p])) {
                in_arm_hlp[b] = 1u;
                const int cls = seh_classify_helper_bone(st, b, nullptr, 0, nullptr);
                if (cls == 1 || cls == -1)
                    a.arm_helpers.push_back(b);
            }
        }
    }
    a.used_max_bone = compute_used_max_bone(a);
    a.prefix_cnt = seh_read_prefix(st, a.used_max_bone, a.prefix_grps, Active::kMaxPrefixGrps,
                                   nullptr, &a.prefix_covered, &a.grp0_cnt);
    if (a.prefix_cnt < 0)
        a.prefix_cnt = 0;

    char buf[512];
    int len = std::snprintf(buf, sizeof(buf),
                  "%s: skel %d, %d clip bones, %zu write, pos %d (live=%d, lbasis=%d, leg=%.2fm, scale=%.2f, bias=%+.3fm), basis (%.2f %.2f %.2f %.2f) [bind %.2f %.2f %.2f %.2f]",
                  a.clip_name.c_str(), n, a.rt.mapped, a.rt.write.size(),
                  a.chosen_pos.empty() ? -1 : a.chosen_pos[0], a.rt.used_live_idle ? 1 : 0, a.rt.used_live_basis ? 1 : 0,
                  a.rt.leg_length, a.rt.scale, a.rt.ground_bias,
                  a.rt.basis.x, a.rt.basis.y, a.rt.basis.z, a.rt.basis.w,
                  a.rt.bind_basis.x, a.rt.bind_basis.y, a.rt.bind_basis.z, a.rt.bind_basis.w);
    if (a.clip->version >= 3 && len > 0 && len < static_cast<int>(sizeof(buf)))
        len += std::snprintf(buf + len, sizeof(buf) - len, ", axes: %d same, %d flip, %d turn%s%s",
                             a.rt.axes_same, a.rt.axes_flipped, a.rt.axes_turned,
                             a.rt.turned_detail.empty() ? "" : " >20d:", a.rt.turned_detail.c_str());
    if (a.clip->version >= 3 && len > 0 && len < static_cast<int>(sizeof(buf))) {
        std::snprintf(buf + len, sizeof(buf) - len, ", fa_tw=(%+.1fd,%+.1fd), fingers %d, v%u rest %d palm %d",
                      a.rt.arm_fa_rest_twist[0] * 57.29578f, a.rt.arm_fa_rest_twist[1] * 57.29578f, a.rt.finger_fixed,
                      a.clip->version, a.rt.rest_turned, a.rt.rest_palm);
    }
    a.note = buf;
    return true;
}

// Instant zero-latency preparation when switching clips on an already-calibrated skeleton.
// Preserves the ped's standing idle grounding/facing so stand<->walk transitions have zero
// height jump and zero 1-frame cloth/expression pop.
bool prepare_from_cached(Active& a, const Active& old)
{
    const int n = static_cast<int>(old.skel.parent.size());
    if (n <= 0 || n > kMaxBones || old.live_lrot.size() != static_cast<size_t>(n) ||
        old.live_lpos.size() != static_cast<size_t>(n))
        return false;
    a.skel.parent = old.skel.parent;
    a.skel.bind_rot = old.skel.bind_rot;
    a.skel.bind_pos = old.skel.bind_pos;
    a.skel.entry_bone = a.entry_bone;
    for (int& b : a.skel.entry_bone)
        if (b >= n)
            b = -1;
    a.rt.keep_game_palm = g.finger_game_palm.load(std::memory_order_relaxed);
    if (!a.rt.prepare(*a.clip, a.skel)) {
        a.note = a.rt.note;
        return false;
    }
    a.live_lrot = old.live_lrot;
    a.live_lpos = old.live_lpos;
    a.chosen_pos = old.chosen_pos;
    a.live_legs_complete = old.live_legs_complete;
    a.rt.configure_grounding(*a.clip, a.skel, a.chosen_pos, a.live_lrot, a.live_lpos, a.live_legs_complete, !a.fixed_facing);
    a.arm_helpers = old.arm_helpers;
    a.bind_scale = old.bind_scale;
    a.hlp_cached_records = old.hlp_cached_records;
    a.hlp_cached_rec_n = old.hlp_cached_rec_n;
    a.hlp_rot_idx = old.hlp_rot_idx;
    a.hlp_pos_idx = old.hlp_pos_idx;
    a.hlp_scl_idx = old.hlp_scl_idx;
    a.used_max_bone = compute_used_max_bone(a);
    if (old.prefix_cnt <= 0 || a.used_max_bone >= old.prefix_covered)
        return false;
    std::memcpy(a.prefix_grps, old.prefix_grps, sizeof(a.prefix_grps));
    a.prefix_cnt = old.prefix_cnt;
    a.prefix_covered = old.prefix_covered;
    a.grp0_cnt = old.grp0_cnt;

    char buf[512];
    int len = std::snprintf(buf, sizeof(buf),
                  "%s: skel %d, %d clip bones, %zu write, pos %d (cached, live=%d, lbasis=%d, leg=%.2fm, scale=%.2f, bias=%+.3fm), basis (%.2f %.2f %.2f %.2f)",
                  a.clip_name.c_str(), n, a.rt.mapped, a.rt.write.size(),
                  a.chosen_pos.empty() ? -1 : a.chosen_pos[0], a.rt.used_live_idle ? 1 : 0, a.rt.used_live_basis ? 1 : 0,
                  a.rt.leg_length, a.rt.scale, a.rt.ground_bias,
                  a.rt.basis.x, a.rt.basis.y, a.rt.basis.z, a.rt.basis.w);
    if (a.clip->version >= 3 && len > 0 && len < static_cast<int>(sizeof(buf)))
        len += std::snprintf(buf + len, sizeof(buf) - len, ", axes: %d same, %d flip, %d turn%s%s",
                             a.rt.axes_same, a.rt.axes_flipped, a.rt.axes_turned,
                             a.rt.turned_detail.empty() ? "" : " >20d:", a.rt.turned_detail.c_str());
    if (a.clip->version >= 3 && len > 0 && len < static_cast<int>(sizeof(buf)))
        std::snprintf(buf + len, sizeof(buf) - len, ", fa_tw=(%+.1fd,%+.1fd), fingers %d, v%u rest %d palm %d",
                      a.rt.arm_fa_rest_twist[0] * 57.29578f, a.rt.arm_fa_rest_twist[1] * 57.29578f, a.rt.finger_fixed,
                      a.clip->version, a.rt.rest_turned, a.rt.rest_palm);
    a.note = buf;
    return true;
}

void prepare_guarded(Active* a, void* state, const float* frame, const uint8_t* records, int fast_n)
{
    if (!a || a->state != state || a->prep.load(std::memory_order_acquire) != 0)
        return;
    a->in_use.fetch_add(1, std::memory_order_acq_rel);
    {
        std::unique_lock lock(a->mtx);
        if (a->prep.load(std::memory_order_relaxed) == 0)
            a->prep.store(prepare(*a, frame, records, fast_n) ? 1 : -1, std::memory_order_release);
    }
    a->in_use.fetch_sub(1, std::memory_order_acq_rel);
}

float compute_weight(const Active& a, double now)
{
    const float elapsed = static_cast<float>(now - a.t_created);
    float w = std::fmin(1.0f, std::fmax(0.0f, elapsed) / a.blend_in);
    w = w * w * (3.0f - 2.0f * w); // 1.0.56: eased in and out (a linear ramp starts and ends with a visible kink)
    const double ts = a.t_stop.load(std::memory_order_acquire);
    if (ts > 0)
        w *= std::fmin(1.0f, std::fmax(0.0f, 1.0f - static_cast<float>(now - ts) / kBlendOut));
    return w;
}

void bump_pass_counter(Active& a, PassKind pass)
{
    if (pass == kPassCloth)
        a.cloth_calls.fetch_add(1, std::memory_order_relaxed);
    else if (pass == kPassExpr)
        a.expr_calls.fetch_add(1, std::memory_order_relaxed);
    else
        a.calls.fetch_add(1, std::memory_order_relaxed);
}

// [arms] in <game>/plugins/vi-emotes-pose.ini. Missing file/keys = v1.2.1 defaults (v1.1.1 arm look,
// Re-read on player `play` only when vi-emotes-pose.ini mtime actually changed (zero disk I/O stutter).
void load_arm_config()
{
    if (g.ini_path.empty())
        return;
    const wchar_t* f = g.ini_path.c_str();
    static bool s_loaded = false;
    static uint64_t s_last_mtime = 0;
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    uint64_t mtime = 0;
    if (GetFileAttributesExW(f, GetFileExInfoStandard, &fad)) {
        mtime = (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) | fad.ftLastWriteTime.dwLowDateTime;
    }
    if (s_loaded && mtime == s_last_mtime)
        return;
    s_loaded = true;
    s_last_mtime = mtime;
    auto get_f = [&](const wchar_t* key, float def, float lo, float hi) {
        wchar_t buf[64]{};
        GetPrivateProfileStringW(L"arms", key, L"", buf, 64, f);
        if (!buf[0])
            return def;
        const float v = static_cast<float>(_wtof(buf));
        return std::fmax(lo, std::fmin(hi, v));
    };
    const bool hinge = GetPrivateProfileIntW(L"arms", L"elbow_hinge", 0, f) != 0;
    const bool clamp = GetPrivateProfileIntW(L"arms", L"clavicle_clamp", 0, f) != 0;
    const int mode = std::clamp(static_cast<int>(GetPrivateProfileIntW(L"arms", L"helper_reset", 1, f)), 0, 2);
    const float mdeg = get_f(L"helper_max_deg", 75.0f, 10.0f, 180.0f);
    const float mmm = get_f(L"helper_max_mm", 80.0f, 5.0f, 500.0f);
    const bool ldiff = GetPrivateProfileIntW(L"debug", L"loop_diff", 0, f) != 0;
    const bool palm = GetPrivateProfileIntW(L"fingers", L"game_palm", 1, f) != 0;
    g.finger_game_palm.store(palm, std::memory_order_relaxed);
    g.arm_elbow_hinge.store(hinge, std::memory_order_relaxed);
    g.arm_clav_clamp.store(clamp, std::memory_order_relaxed);
    g.arm_helper_mode.store(mode, std::memory_order_relaxed);
    g.arm_helper_max_deg.store(mdeg, std::memory_order_relaxed);
    g.arm_helper_max_mm.store(mmm, std::memory_order_relaxed);
    g.diag_loop_diff.store(ldiff, std::memory_order_relaxed);
    char buf[192];
    std::snprintf(buf, sizeof(buf), "elbow_hinge=%d clavicle_clamp=%d helper_reset=%d (%s) max=%.0fd/%.0fmm, fingers game_palm=%d",
                  hinge ? 1 : 0, clamp ? 1 : 0, mode, mode == 0 ? "live" : (mode == 1 ? "guard" : "full"), mdeg, mmm, palm ? 1 : 0);
    if (g.arm_cfg_logged != buf) {
        g.arm_cfg_logged = buf;
        plog(VISE_LOG_INFO, "vi-emotes-pose: arms: %s", buf);
    }
}

void reset_arm_helpers(Active& a, float* frame, const uint8_t* records, int rec_n, size_t frame_bytes, float w, bool record_stats)
{
    const int mode = g.arm_helper_mode.load(std::memory_order_relaxed);
    if (mode <= 0 || a.arm_helpers.empty() || !is_valid_frame_ptr(frame) || !is_valid_ptr(records) || w <= 1e-4f)
        return;
    const bool guard = (mode == 1);
    const float max_deg = g.arm_helper_max_deg.load(std::memory_order_relaxed);
    const float max_m = g.arm_helper_max_mm.load(std::memory_order_relaxed) * 0.001f;
    // Guard mode: while the emote is blending (start from idle, emote-to-emote switch, stop) the arm
    // helpers still carry GTA VI's idle state (crossed arms) and lagging muscle/sleeve springs, so pin
    // them to bind exactly like v1.2; once at full weight (solver reset fires there) ease them back to
    // live over kHelperFadeIn so corrective deltoid/bicep/forearm-twist shapes return without a pop.
    float fw = 0.0f;
    if (guard) {
        const double now = anim_now_s();
        const bool stopping = a.t_stop.load(std::memory_order_relaxed) > 0.0;
        if (!stopping && compute_weight(a, now) < 0.999f) {
            a.hlp_live_t = -1.0;
            fw = 1.0f;
        } else if (a.hlp_live_t < 0.0) {
            if (!stopping)
                a.hlp_live_t = now;
            fw = 1.0f;
        } else {
            const float u = std::fmin(1.0f, std::fmax(0.0f, static_cast<float>(now - a.hlp_live_t) / kHelperFadeIn));
            fw = 1.0f - u * u * (3.0f - 2.0f * u);
        }
    }
    const size_t nh = a.arm_helpers.size();
    if (a.hlp_cached_records != records || a.hlp_cached_rec_n != rec_n || a.hlp_rot_idx.size() != nh) {
        a.hlp_cached_records = records;
        a.hlp_cached_rec_n = rec_n;
        a.hlp_rot_idx.assign(nh, -1);
        a.hlp_pos_idx.assign(nh, -1);
        a.hlp_scl_idx.assign(nh, -1);
        std::vector<int> raw_r(nh, 0xFFFF), raw_p(nh, 0xFFFF), raw_s(nh, 0xFFFF);
        std::vector<int> m_r(nh, 0), m_p(nh, 0), m_s(nh, 0), cnt_r(nh, 0), cnt_p(nh, 0), cnt_s(nh, 0);
        if (seh_read_records(records, rec_n, a.arm_helpers.data(), static_cast<int>(nh), 2, raw_r.data()) &&
            seh_read_records(records, rec_n, a.arm_helpers.data(), static_cast<int>(nh), 0, raw_p.data()) &&
            seh_read_records(records, rec_n, a.arm_helpers.data(), static_cast<int>(nh), 4, raw_s.data())) {
            for (size_t k = 0; k < nh; ++k) {
                m_r[k] = raw_r[k] & 0x7FFF;
                m_p[k] = raw_p[k] & 0x7FFF;
                m_s[k] = raw_s[k] & 0x7FFF;
            }
            if (seh_count_channel_readers(records, rec_n, 2, m_r.data(), static_cast<int>(nh), cnt_r.data()) &&
                seh_count_channel_readers(records, rec_n, 0, m_p.data(), static_cast<int>(nh), cnt_p.data()) &&
                seh_count_channel_readers(records, rec_n, 4, m_s.data(), static_cast<int>(nh), cnt_s.data())) {
                for (size_t k = 0; k < nh; ++k) {
                    if (!(raw_r[k] & 0x8000) && cnt_r[k] == 1)
                        a.hlp_rot_idx[k] = m_r[k];
                    if (!(raw_p[k] & 0x8000) && cnt_p[k] == 1)
                        a.hlp_pos_idx[k] = m_p[k];
                    if (!(raw_s[k] & 0x8000) && cnt_s[k] == 1)
                        a.hlp_scl_idx[k] = m_s[k];
                }
            }
        }
    }
    float mt_deg = 0.0f;
    float mt_mm = 0.0f;
    float mt_scl = 0.0f;
    const bool have_scl = a.bind_scale.size() == a.skel.bind_rot.size();
    for (size_t k = 0; k < nh; ++k) {
        const int hb = a.arm_helpers[k];
        if (hb < 0 || hb >= rec_n || (hb < static_cast<int>(a.posed_mask.size()) && !a.posed_mask[hb]))
            continue;
        const int rch = a.hlp_rot_idx[k];
        if (rch >= 0) {
            const Q bq = qnorm(a.skel.bind_rot[hb]);
            const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
            if (record_stats || guard) {
                float out[4]{};
                if (seh_read_channel(frame, rch, frame_bytes, bind, out, 4)) {
                    const Q lq = qnorm(Q{out[0], out[1], out[2], out[3]});
                    const float deg = 2.0f * std::acos(std::fmin(1.0f, std::fabs(qdot(lq, bq)))) * 57.29578f;
                    if (deg > mt_deg)
                        mt_deg = deg;
                    if (guard && (deg > max_deg || fw > 1e-4f)) {
                        // Guard: keep GTA VI's corrective deltoid/bicep/forearm-twist helpers live and only
                        // pull a runaway helper (bistable 120 deg state) back onto the max_deg cone.
                        Q lim = (deg > max_deg && deg > 1e-3f) ? qnorm(slerp(bq, lq, max_deg / deg)) : lq;
                        if (fw > 1e-4f)
                            lim = qnorm(slerp(lim, bq, fw));
                        const float ours[4] = {lim.x, lim.y, lim.z, lim.w};
                        seh_blend_channel(frame, rch, frame_bytes, bind, ours, w, 4);
                    }
                }
            }
            if (!guard)
                seh_blend_channel(frame, rch, frame_bytes, bind, bind, w, 4);
        }
        const int pch = a.hlp_pos_idx[k];
        if (pch >= 0) {
            const V3& bp = a.skel.bind_pos[hb];
            const float bind[4] = {bp.x, bp.y, bp.z, 0.0f};
            if (record_stats || guard) {
                float out[3]{};
                if (seh_read_channel(frame, pch, frame_bytes, bind, out, 3)) {
                    const V3 d{out[0] - bp.x, out[1] - bp.y, out[2] - bp.z};
                    const float dm = len(d);
                    if (dm * 1000.0f > mt_mm)
                        mt_mm = dm * 1000.0f;
                    if (guard && (dm > max_m || fw > 1e-4f)) {
                        const float keep = ((dm > max_m && dm > 1e-6f) ? (max_m / dm) : 1.0f) * (1.0f - fw);
                        const V3 lim = bp + d * keep;
                        const float ours[4] = {lim.x, lim.y, lim.z, 0.0f};
                        seh_blend_channel(frame, pch, frame_bytes, bind, ours, w, 3);
                    }
                }
            }
            if (!guard)
                seh_blend_channel(frame, pch, frame_bytes, bind, bind, w, 3);
        }
        const int sch = a.hlp_scl_idx[k];
        if (sch >= 0 && have_scl && record_stats) {
            const Q& bs = a.bind_scale[hb];
            const float bind[4] = {bs.x, bs.y, bs.z, bs.w};
            float out[3]{};
            if (seh_read_channel(frame, sch, frame_bytes, bind, out, 3)) {
                const float ds = std::fmax(std::fabs(out[0] - bs.x), std::fmax(std::fabs(out[1] - bs.y), std::fabs(out[2] - bs.z)));
                if (ds > mt_scl)
                    mt_scl = ds;
            }
        }
    }
    if (record_stats) {
        a.mt_hlp_deg.store(mt_deg, std::memory_order_relaxed);
        a.mt_hlp_mm.store(mt_mm, std::memory_order_relaxed);
        a.mt_hlp_scl.store(mt_scl, std::memory_order_relaxed);
    }
}

void apply(Active& a, float* frame, uint8_t* records, int rec_count, size_t frame_bytes, PassKind pass, double now,
           int* out_marker_idx, uint32_t out_marker_bits[4], float weight_override = -1.0f, float hlp_w_override = -1.0f,
           const HandIKTarget* hand_ik = nullptr)
{
    std::unique_lock lock(a.mtx);
    if ((pass == kPassPose || pass == kPassFastPose) && a.prep.load(std::memory_order_relaxed) == 0)
        a.prep.store(prepare(a, frame, records, pass == kPassFastPose ? rec_count : 0) ? 1 : -1, std::memory_order_release);
    if (a.prep.load(std::memory_order_relaxed) != 1) {
        a.bail.store(1, std::memory_order_relaxed);
        return;
    }
    if (!is_valid_frame_ptr(frame) || !is_valid_ptr(records)) {
        a.bail.store(2, std::memory_order_relaxed);
        return;
    }

    const auto* st = static_cast<const uint8_t*>(a.state);
    const int n = static_cast<int>(a.skel.parent.size());
    int cur_bc = 0;
    if (!seh_check_prefix(st, a.prefix_grps, a.prefix_cnt, a.used_max_bone + 1, &cur_bc)) {
        a.bail.store(3, std::memory_order_relaxed);
        return;
    }
    const int eff_n = (cur_bc < n) ? cur_bc : n;
    const int rec_n = (rec_count > 0 && rec_count < eff_n) ? rec_count : eff_n;
    a.posed_mask.assign(n, 0);
    if (pass == kPassFastPose) {
        for (int b = 0; b < rec_n; ++b)
            a.posed_mask[b] = 1u;
    } else if (!seh_bone_posed_mask(st, n, eff_n, a.posed_mask.data())) {
        a.bail.store(4, std::memory_order_relaxed);
        return;
    }
    a.bail.store(0, std::memory_order_relaxed);

    const float raw_w = compute_weight(a, now);
    const double ts = a.t_stop.load(std::memory_order_acquire);
    if (ts > 0 && raw_w <= 0.0f && weight_override < 0.0f) {
        a.finished.store(true, std::memory_order_release);
        return;
    }
    const float w = (weight_override >= 0.0f) ? weight_override : raw_w;
    const float cur_rate = a.rate.load(std::memory_order_relaxed);
    if (!a.rate_driven && std::fabs(cur_rate - 1.0f) < 1e-4f) {
        a.anim_t = std::fmax(0.0, now - a.t_start);
        a.last_eval_now = now;
    } else {
        if (!a.rate_driven) {
            a.rate_driven = true;
            a.anim_t = std::fmax(0.0, now - a.t_start);
            a.last_eval_now = now;
        }
        double dt = now - a.last_eval_now;
        if (dt > 0.0) {
            if (dt > 0.1)
                dt = 0.1;
            a.anim_t += dt * static_cast<double>(cur_rate);
            a.last_eval_now = now;
        }
    }
    const int count = static_cast<int>(a.rt.write.size());
    std::vector<int>& idx = a.rot_index;
    idx.resize(count);
    if (!seh_read_records(records, rec_n, a.rt.write.data(), count, 2, idx.data()))
        return;
    std::vector<int>& readers = a.shared_check;
    readers.resize(count);
    a.masked.resize(count);
    for (int i = 0; i < count; ++i)
        a.masked[i] = idx[i] & 0x7FFF;
    if (!seh_count_channel_readers(records, rec_n, 2, a.masked.data(), count, readers.data()))
        return;

    // Read current frame's live SKEL_ROOT rotation (parent < 0) so any tilt/roll/turn on
    // SKEL_ROOT is cancelled in real time instead of tilting the dancing body.
    Q live_root_rot = a.skel.bind_rot[0];
    if (rec_n > 0 && a.posed_mask[0]) {
        int r0 = 0;
        const int b0 = 0;
        if (seh_read_records(records, rec_n, &b0, 1, 2, &r0) && !(r0 & 0x8000)) {
            const Q& bq = a.skel.bind_rot[0];
            const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
            float out[4]{};
            if (seh_read_channel(frame, r0 & 0x7FFF, frame_bytes, bind, out, 4))
                live_root_rot = qnorm(Q{out[0], out[1], out[2], out[3]});
        }
    }

    // Build writability mask BEFORE evaluate() so children of missing-track LOD parents
    // compute exact local rotations relative to the parent's actual rotation in `frame`.
    a.writable.resize(count);
    a.fallback_lrot.resize(count);
    int no_track = 0, shared = 0;
    for (int i = 0; i < count; ++i) {
        const int b = a.rt.write[i];
        const bool has_track = !(idx[i] & 0x8000);
        const bool is_shared = has_track && readers[i] > 1;
        const bool ok_w = has_track && !is_shared && b >= 0 && b < rec_n && a.posed_mask[b];
        a.writable[i] = ok_w ? 1u : 0u;
        if (!has_track)
            ++no_track;
        else if (is_shared)
            ++shared;
        if (!ok_w) {
            Q actual = (b >= 0 && b < n) ? a.skel.bind_rot[b] : Q{};
            if (has_track && b >= 0 && b < rec_n && a.posed_mask[b]) {
                const float bind[4] = {actual.x, actual.y, actual.z, actual.w};
                float out[4]{};
                if (seh_read_channel(frame, a.masked[i], frame_bytes, bind, out, 4))
                    actual = qnorm(Q{out[0], out[1], out[2], out[3]});
            }
            a.fallback_lrot[i] = actual;
        }
    }

    a.rt.use_elbow_hinge = g.arm_elbow_hinge.load(std::memory_order_relaxed);
    a.rt.use_clavicle_clamp = g.arm_clav_clamp.load(std::memory_order_relaxed);
    a.rt.evaluate(*a.clip, a.skel, static_cast<float>(std::fmax(0.0, a.anim_t)), a.rot, a.pos,
                  &live_root_rot, a.writable.data(), a.fallback_lrot.data(), hand_ik);

    int written = 0;
    for (int i = 0; i < count; ++i) {
        if (!a.writable[i])
            continue;
        const int b = a.rt.write[i];
        const Q& bq = a.skel.bind_rot[b];
        const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
        const float ours[4] = {a.rot[i].x, a.rot[i].y, a.rot[i].z, a.rot[i].w};
        uint32_t wbits[4]{};
        if (seh_blend_channel(frame, a.masked[i], frame_bytes, bind, ours, w, 4, wbits)) {
            if (written == 0 && out_marker_idx && out_marker_bits) {
                *out_marker_idx = a.masked[i];
                std::memcpy(out_marker_bits, wbits, 16);
            }
            ++written;
        }
    }
    // For LOD/crowd peds whose crExpressions job never runs (expr_calls == 0), drive RB_*
    // shoulder/forearm roll bones directly from the posed UpperArm / Hand axial twist so
    // shoulders and forearms deform smoothly instead of staying frozen at idle roll.
    if (a.clip->version >= 3 && a.expr_calls.load(std::memory_order_relaxed) == 0) {
        auto twist_x_of = [](Q q) -> float {
            q = qnorm(q);
            if (q.w < 0.0f)
                q = {-q.x, -q.y, -q.z, -q.w};
            const float l = std::hypot(q.x, q.w);
            if (l < 1e-6f)
                return 0.0f;
            return 2.0f * std::atan2(q.x / l, q.w / l);
        };
        auto write_rb = [&](int rb, Q target_q) {
            if (rb < 0 || rb >= rec_n || !a.posed_mask[rb])
                return;
            int ridx = 0;
            if (!seh_read_records(records, rec_n, &rb, 1, 2, &ridx) || (ridx & 0x8000))
                return;
            const int rmasked = ridx & 0x7FFF;
            int rcnt = 0;
            if (!seh_count_channel_readers(records, rec_n, 2, &rmasked, 1, &rcnt) || rcnt != 1)
                return;
            const Q& bq = a.skel.bind_rot[rb];
            const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
            const float ours[4] = {target_q.x, target_q.y, target_q.z, target_q.w};
            seh_blend_channel(frame, rmasked, frame_bytes, bind, ours, w, 4);
        };
        for (int side = 0; side < 2; ++side) {
            const int wi_u = a.rt.arm_write_idx[side][0];
            const int wi_h = a.rt.arm_write_idx[side][2];
            const int bu = a.rt.arm_bones[side][0];
            const int bf = a.rt.arm_bones[side][1];
            const int bh = a.rt.arm_bones[side][2];
            if (a.rb_arm[side] >= 0 && wi_u >= 0 && bu >= 0 && a.writable[wi_u]) {
                const Q dq = mul(conj(a.skel.bind_rot[bu]), a.rot[wi_u]);
                const float tw = twist_x_of(dq);
                const float half = -0.5f * tw;
                const Q rx{std::sin(0.5f * half), 0.0f, 0.0f, std::cos(0.5f * half)};
                if (a.skel.parent[a.rb_arm[side]] == bu) {
                    write_rb(a.rb_arm[side], qnorm(mul(a.skel.bind_rot[a.rb_arm[side]], rx)));
                }
            }
            if (a.rb_fore[side] >= 0 && wi_h >= 0 && bh >= 0 && bf >= 0 && a.writable[wi_h]) {
                const Q dq = mul(conj(a.skel.bind_rot[bh]), a.rot[wi_h]);
                const float tw = twist_x_of(dq);
                const float half = 0.5f * tw;
                const Q rx{std::sin(0.5f * half), 0.0f, 0.0f, std::cos(0.5f * half)};
                if (a.skel.parent[a.rb_fore[side]] == bf) {
                    write_rb(a.rb_fore[side], qnorm(mul(a.skel.bind_rot[a.rb_fore[side]], rx)));
                }
            }
        }
    }
    // body height / sway: SKEL_ROOT (preferred) or pelvis/spine_root, skipping shared channels
    int pos_written = 0;
    for (size_t k = 0; k < a.rt.pos_bones.size() && k < a.pos.size(); ++k) {
        int pidx = 0;
        const int pb = a.rt.pos_bones[k];
        if (pb < 0 || pb >= rec_n || !a.posed_mask[pb])
            continue;
        if (seh_read_records(records, rec_n, &pb, 1, 0, &pidx) && !(pidx & 0x8000)) {
            const int pmasked = pidx & 0x7FFF;
            int preaders = 0;
            if (seh_count_channel_readers(records, rec_n, 0, &pmasked, 1, &preaders) && preaders <= 1) {
                const V3& bp = a.skel.bind_pos[pb];
                const float bind[4] = {bp.x, bp.y, bp.z, 0};
                const float ours[4] = {a.pos[k].x, a.pos[k].y, a.pos[k].z, 0};
                if (seh_blend_channel(frame, pmasked, frame_bytes, bind, ours, w, 3))
                    ++pos_written;
            }
        }
    }
    // On kPassPose (AFTER GTA VI's 0x048B0590 expression/cloth pass and right BEFORE eval_pose
    // skins the mesh), reset dedicated arm/shoulder helper bones (rot & pos) to bind pose
    // (blended by hlp_w, kept at 1.0 during active emote-to-emote switches so idle never flashes).
    if (pass == kPassPose) {
        const float hw = (hlp_w_override >= 0.0f) ? hlp_w_override : w;
        reset_arm_helpers(a, frame, records, rec_n, frame_bytes, hw, true);
    }

    // Trigger GTA VI's cloth solver reset once after blend-in/emote switch finishes (never on
    // short 0.5s loops like Best Mates/Take The L/Floss where periodic resets could twitch hem cloth).
    if (pass == kPassPose && a.clip && w >= 0.999f && !a.blend_reset_done &&
        a.t_stop.load(std::memory_order_relaxed) == 0.0) {
        a.blend_reset_done = true;
        const int hi_s = g.slot_hi.load(std::memory_order_relaxed);
        for (int si = 0; si < hi_s; ++si) {
            if (g.slots[si].cur.load(std::memory_order_relaxed) == &a) {
                g.slots[si].reset_gen.fetch_add(1u, std::memory_order_release);
                break;
            }
        }
    }

    // Optional 902-bone Loop-1 vs Loop-N diff on slot 0 (disabled by default to keep pose pass hitch-free;
    // opt in via [debug] loop_diff=1 in vi-emotes-pose.ini).
    if (g.diag_loop_diff.load(std::memory_order_relaxed) && pass == kPassPose && a.clip && a.clip->loop &&
        w >= 0.999f && a.t_stop.load(std::memory_order_relaxed) == 0.0 &&
        g.slots[0].cur.load(std::memory_order_relaxed) == &a) {
        const double intro_d = static_cast<double>(a.clip->intro_duration());
        const double loop_d = (a.clip->frames > a.clip->loop_start && a.clip->fps > 0.0f)
                                  ? static_cast<double>(a.clip->frames - a.clip->loop_start) / a.clip->fps
                                  : 0.0;
        if (loop_d >= 1.5 && a.anim_t >= intro_d + 1.0) {
            const double rel = a.anim_t - intro_d;
            const int lidx = static_cast<int>(rel / loop_d);
            const double phase = std::fmod(rel, loop_d);
            if (!a.snap_taken && lidx == 0) {
                a.snap_rot.assign(n, Q{});
                a.snap_pos.assign(n, V3{});
                a.snap_has_r.assign(n, 0);
                a.snap_has_p.assign(n, 0);
                for (int b = 0; b < rec_n; ++b) {
                    if (!a.posed_mask[b])
                        continue;
                    int ridx = 0, pidx = 0;
                    if (seh_read_records(records, rec_n, &b, 1, 2, &ridx) && !(ridx & 0x8000)) {
                        const Q& bq = a.skel.bind_rot[b];
                        const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
                        float out[4]{};
                        if (seh_read_channel(frame, ridx & 0x7FFF, frame_bytes, bind, out, 4)) {
                            a.snap_rot[b] = qnorm(Q{out[0], out[1], out[2], out[3]});
                            a.snap_has_r[b] = 1u;
                        }
                    }
                    if (seh_read_records(records, rec_n, &b, 1, 0, &pidx) && !(pidx & 0x8000)) {
                        const V3& bp = a.skel.bind_pos[b];
                        const float bind[4] = {bp.x, bp.y, bp.z, 0.0f};
                        float out[3]{};
                        if (seh_read_channel(frame, pidx & 0x7FFF, frame_bytes, bind, out, 3)) {
                            a.snap_pos[b] = {out[0], out[1], out[2]};
                            a.snap_has_p[b] = 1u;
                        }
                    }
                }
                a.snap_phase = phase;
                a.snap_loop_idx = 0;
                a.snap_taken = true;
            } else if (a.snap_taken && lidx > a.snap_loop_idx && std::fabs(phase - a.snap_phase) < 0.045) {
                a.snap_loop_idx = lidx;
                struct DiffItem {
                    int b, p;
                    float deg, mm;
                    bool wr;
                };
                std::vector<DiffItem> items;
                float wr_max_deg = 0.0f;
                for (int b = 0; b < rec_n; ++b) {
                    if (!a.posed_mask[b])
                        continue;
                    float deg = 0.0f, mm = 0.0f;
                    if (a.snap_has_r[b]) {
                        int ridx = 0;
                        if (seh_read_records(records, rec_n, &b, 1, 2, &ridx) && !(ridx & 0x8000)) {
                            const Q& bq = a.skel.bind_rot[b];
                            const float bind[4] = {bq.x, bq.y, bq.z, bq.w};
                            float out[4]{};
                            if (seh_read_channel(frame, ridx & 0x7FFF, frame_bytes, bind, out, 4)) {
                                const Q lq = qnorm(Q{out[0], out[1], out[2], out[3]});
                                deg = 2.0f * std::acos(std::fmin(1.0f, std::fabs(qdot(lq, a.snap_rot[b])))) * 57.29578f;
                            }
                        }
                    }
                    if (a.snap_has_p[b]) {
                        int pidx = 0;
                        if (seh_read_records(records, rec_n, &b, 1, 0, &pidx) && !(pidx & 0x8000)) {
                            const V3& bp = a.skel.bind_pos[b];
                            const float bind[4] = {bp.x, bp.y, bp.z, 0.0f};
                            float out[3]{};
                            if (seh_read_channel(frame, pidx & 0x7FFF, frame_bytes, bind, out, 3)) {
                                mm = len(V3{out[0] - a.snap_pos[b].x, out[1] - a.snap_pos[b].y, out[2] - a.snap_pos[b].z}) * 1000.0f;
                            }
                        }
                    }
                    const bool is_wr = a.rt.in_write[b] != 0;
                    if (is_wr && deg > wr_max_deg)
                        wr_max_deg = deg;
                    if (deg > 2.0f || mm > 2.0f)
                        items.push_back({b, a.skel.parent[b], deg, mm, is_wr});
                }
                std::sort(items.begin(), items.end(), [](const DiffItem& x, const DiffItem& y) {
                    return (x.deg + x.mm * 0.5f) > (y.deg + y.mm * 0.5f);
                });
                char dbuf[512];
                int dlen = std::snprintf(dbuf, sizeof(dbuf), "L1->L%d (ph=%.2fs, wr_max=%.1fd, changed=%zu):",
                                         lidx + 1, phase, wr_max_deg, items.size());
                for (size_t k = 0; k < items.size() && k < 6 && dlen > 0 && dlen < static_cast<int>(sizeof(dbuf)) - 48; ++k) {
                    dlen += std::snprintf(dbuf + dlen, sizeof(dbuf) - dlen, " %sb%d/p%d:%.1fd/%.1fmm",
                                          items[k].wr ? "*" : "", items[k].b, items[k].p, items[k].deg, items[k].mm);
                }
                a.diff_report = dbuf;
                a.diff_ready.store(true, std::memory_order_release);
            }
        }
    }
    bump_pass_counter(a, pass);
    if (written > 0 || pass == kPassPose || pass == kPassFastPose) {
        a.written.store(written, std::memory_order_relaxed);
        a.pos_written.store(pos_written, std::memory_order_relaxed);
        a.no_track.store(no_track, std::memory_order_relaxed);
        a.shared.store(shared, std::memory_order_relaxed);
    }
}

void apply_guarded(Active* a, void* state, float* frame, uint8_t* records, int rec_count, size_t frame_bytes,
                   PassKind pass, double now, int* out_marker_idx, uint32_t out_marker_bits[4],
                   float weight_override = -1.0f, float hlp_w_override = -1.0f, const HandIKTarget* hand_ik = nullptr)
{
    if (!a || a->state != state || a->finished.load(std::memory_order_acquire))
        return;
    if (pass != kPassPose && pass != kPassFastPose && a->prep.load(std::memory_order_acquire) != 1)
        return;
    a->in_use.fetch_add(1, std::memory_order_acq_rel);
    apply(*a, frame, records, rec_count, frame_bytes, pass, now, out_marker_idx, out_marker_bits,
          weight_override, hlp_w_override, hand_ik);
    a->in_use.fetch_sub(1, std::memory_order_acq_rel);
}

void apply_slot(Slot& sl, int slot_idx, void* state, float* frame, uint8_t* records, int rec_count, size_t frame_bytes,
                PassKind pass)
{
    Active* cur = sl.cur.load(std::memory_order_acquire);
    if (!cur || cur->state != state)
        return;
    if (pass == kPassPose || pass == kPassFastPose)
        cur->seen.fetch_add(1, std::memory_order_relaxed);
    if (pass == kPassCloth && slot_idx > 0)
        g.npc_cloth_hits.fetch_add(1, std::memory_order_relaxed);
    if ((pass == kPassPose || pass == kPassFastPose) && cur->prep.load(std::memory_order_acquire) == 0)
        prepare_guarded(cur, state, frame, records, pass == kPassFastPose ? rec_count : 0);

    std::unique_lock slot_lock(sl.frame_mtx);
    cur = sl.cur.load(std::memory_order_acquire);
    if (!cur || cur->state != state)
        return;

    const double now = anim_now_s();
    const bool cur_ready = cur->prep.load(std::memory_order_acquire) == 1;
    const float w_cur = cur_ready ? compute_weight(*cur, now) : 0.0f;
    Active* prev = sl.prev.load(std::memory_order_acquire);
    const bool prev_alive = prev && prev->state == state && !prev->finished.load(std::memory_order_acquire) &&
                            prev->prep.load(std::memory_order_acquire) == 1;
    const bool switching = cur_ready && prev_alive && w_cur < 0.999f &&
                           cur->t_stop.load(std::memory_order_acquire) == 0.0;
    const float hlp_w = switching ? 1.0f : w_cur;

    // Per-frame dedup:
    // - Always dedup repeated cloth_job passes on the same frame so concurrent cloth threads
    //   never write while another cloth solver is reading `frame`.
    // - During partial blends (w < 1.0), also dedup across expr/pose passes so slerps never
    //   compound ??? EXCEPT always run reset_arm_helpers on kPassPose so idle helpers never flash
    //   during the 0.30s emote-to-emote switch transition!
    const bool allow_dedup = (pass == kPassCloth) || !cur_ready || (w_cur < 0.999f);
    if (allow_dedup && sl.last_frame == frame && sl.last_ch_idx >= 0 && (now - sl.last_write_time) < 0.015) {
        uint32_t cur_bits[4]{};
        if (seh_read_raw16(frame, sl.last_ch_idx, frame_bytes, cur_bits) &&
            std::memcmp(cur_bits, sl.last_ch_bits, 16) == 0) {
            if (pass == kPassPose && cur_ready && hlp_w > 1e-4f) {
                cur->in_use.fetch_add(1, std::memory_order_acq_rel);
                {
                    std::unique_lock lk(cur->mtx);
                    const int n = static_cast<int>(cur->skel.parent.size());
                    const int rec_n = (rec_count > 0 && rec_count < n) ? rec_count : n;
                    reset_arm_helpers(*cur, frame, records, rec_n, frame_bytes, hlp_w, false);
                }
                cur->in_use.fetch_sub(1, std::memory_order_acq_rel);
            }
            bump_pass_counter(*cur, pass);
            if (pass == kPassPose || pass == kPassFastPose)
                sl.last_frame = nullptr;
            return;
        }
    }

    HandIKTarget ik[2]{};
    bool any_ik = false;
    if (cur_ready && cur->t_stop.load(std::memory_order_acquire) == 0.0) {
        for (int side = 0; side < 2; ++side) {
            const double st = sl.hand_ik[side].stamp.load(std::memory_order_acquire);
            float w_ik = sl.hand_ik[side].w.load(std::memory_order_relaxed);
            if (w_ik > 1e-4f && st > 0.0) {
                const double age = now - st;
                if (age > 0.15) {
                    const float fade = static_cast<float>(1.0 - (age - 0.15) / 0.25);
                    w_ik = (fade > 0.0f) ? (w_ik * fade) : 0.0f;
                }
                if (w_ik > 1e-4f) {
                    ik[side].delta_body = {
                        sl.hand_ik[side].dx.load(std::memory_order_relaxed),
                        sl.hand_ik[side].dy.load(std::memory_order_relaxed),
                        sl.hand_ik[side].dz.load(std::memory_order_relaxed),
                    };
                    ik[side].weight = w_ik;
                    any_ik = true;
                }
            }
        }
    }

    int marker_idx = -1;
    uint32_t marker_bits[4]{};
    if (cur_ready) {
        if (switching) {
            // Keep outgoing emote at full weight (1.0) during the switch blend so GTA VI's
            // underlying idle stance (e.g. crossed arms) can never bleed through between emotes!
            const double pts = prev->t_stop.load(std::memory_order_acquire);
            const float prev_w = (pts <= 0.0 || pts >= now - 0.05) ? 1.0f : -1.0f;
            apply_guarded(prev, state, frame, records, rec_count, frame_bytes, pass, now, &marker_idx, marker_bits, prev_w, 0.0f, nullptr);
        }
        apply_guarded(cur, state, frame, records, rec_count, frame_bytes, pass, now, &marker_idx, marker_bits, -1.0f, hlp_w, any_ik ? ik : nullptr);
    } else if (prev_alive) {
        // Never drop clothes/expressions back to idle for a frame while cur is preparing
        apply_guarded(prev, state, frame, records, rec_count, frame_bytes, pass, now, &marker_idx, marker_bits, 1.0f, 1.0f, nullptr);
    } else {
        cur->job_skips.fetch_add(1, std::memory_order_relaxed);
    }

    if (pass == kPassPose || pass == kPassFastPose) {
        sl.last_frame = nullptr;
    } else if (marker_idx >= 0) {
        sl.last_frame = frame;
        sl.last_write_time = now;
        sl.last_ch_idx = marker_idx;
        std::memcpy(sl.last_ch_bits, marker_bits, 16);
    }
}

void apply_job_frame(void* job, PassKind pass, void** out_reset_solver = nullptr)
{
    if (out_reset_solver)
        *out_reset_solver = nullptr;
    const int hi = g.slot_hi.load(std::memory_order_acquire);
    if (hi <= 0)
        return;
    void* state = nullptr;
    float* frame = nullptr;
    uint8_t* records = nullptr;
    int rec_count = 0;
    size_t frame_bytes = 0;
    bool d2_4 = false;
    bool sig_miss = false;
    void* solver = nullptr;
    const bool ok = seh_job_extract(job, g.base, pass, &state, &frame, &records, &rec_count, &frame_bytes,
                                    &d2_4, &sig_miss, &solver);
    if (!state)
        return;
    for (int i = 0; i < hi; ++i) {
        Slot& sl = g.slots[i];
        Active* cur = sl.cur.load(std::memory_order_acquire);
        if (!cur || cur->state != state)
            continue;
        if (pass == kPassCloth) {
            if (d2_4)
                g.cloth_d2_4.fetch_add(1, std::memory_order_relaxed);
            if (sig_miss)
                g.cloth_sig_miss.fetch_add(1, std::memory_order_relaxed);
        }
        if (ok)
            apply_slot(sl, i, state, frame, records, rec_count, frame_bytes, pass);
        if (pass == kPassCloth && solver && out_reset_solver) {
            const uint32_t gen = sl.reset_gen.load(std::memory_order_acquire);
            if (gen > 0) {
                void* key = reinterpret_cast<void*>(reinterpret_cast<uintptr_t>(solver) | (d2_4 ? 1u : 0u));
                std::unique_lock lk(sl.frame_mtx);
                if (sl.reset_done_gen != gen) {
                    sl.reset_done_gen = gen;
                    sl.reset_done_cnt = 0;
                }
                bool already = false;
                for (int k = 0; k < sl.reset_done_cnt; ++k) {
                    if (sl.reset_done_solvers[k] == key) {
                        already = true;
                        break;
                    }
                }
                if (!already && sl.reset_done_cnt < 8) {
                    sl.reset_done_solvers[sl.reset_done_cnt++] = key;
                    *out_reset_solver = solver;
                }
            }
        }
        break;
    }
}

uintptr_t on_eval_pose(void* state, float* frame, uint8_t* records, uintptr_t defaults)
{
    poll_engine_pause();
    const int hi = g.slot_hi.load(std::memory_order_acquire);
    if (hi > 0 && is_valid_frame_ptr(frame) && is_valid_ptr(records)) {
        for (int i = 0; i < hi; ++i) {
            Slot& sl = g.slots[i];
            Active* cur = sl.cur.load(std::memory_order_acquire);
            if (!cur || cur->state != state)
                continue;
            apply_slot(sl, i, state, frame, records, 0, 0, kPassPose);
            break;
        }
    }
    return g.original(state, frame, records, defaults);
}

uint8_t on_fast_pose_job(void* job)
{
    poll_engine_pause();
    const int hi = g.slot_hi.load(std::memory_order_acquire);
    if (hi > 0) {
        void* state = nullptr;
        float* frame = nullptr;
        uint8_t* records = nullptr;
        int fast_n = 0;
        if (seh_fast_pose_extract(job, &state, &frame, &records, &fast_n)) {
            for (int i = 0; i < hi; ++i) {
                Slot& sl = g.slots[i];
                Active* cur = sl.cur.load(std::memory_order_acquire);
                if (!cur || cur->state != state)
                    continue;
                apply_slot(sl, i, state, frame, records, fast_n, 0, kPassFastPose);
                break;
            }
        }
    }
    return g.fast_pose_original(job);
}

void clean_arm_helpers_after_cloth(void* job)
{
    const int hi = g.slot_hi.load(std::memory_order_acquire);
    if (hi <= 0)
        return;
    void* state = nullptr;
    float* frame = nullptr;
    uint8_t* records = nullptr;
    int rec_count = 0;
    size_t frame_bytes = 0;
    if (!seh_job_extract(job, g.base, kPassCloth, &state, &frame, &records, &rec_count, &frame_bytes, nullptr, nullptr) || !state)
        return;
    for (int i = 0; i < hi; ++i) {
        Slot& sl = g.slots[i];
        Active* cur = sl.cur.load(std::memory_order_acquire);
        if (!cur || cur->state != state)
            continue;
        std::unique_lock slot_lock(sl.frame_mtx);
        cur = sl.cur.load(std::memory_order_acquire);
        if (!cur || cur->state != state || cur->finished.load(std::memory_order_acquire) ||
            cur->prep.load(std::memory_order_acquire) != 1)
            break;
        cur->in_use.fetch_add(1, std::memory_order_acq_rel);
        {
            std::unique_lock lk(cur->mtx);
            const int n = static_cast<int>(cur->skel.parent.size());
            int bc = 0;
            if (!seh_check_prefix(static_cast<const uint8_t*>(state), cur->prefix_grps, cur->prefix_cnt,
                                  cur->used_max_bone + 1, &bc)) {
                cur->in_use.fetch_sub(1, std::memory_order_acq_rel);
                break;
            }
            const int eff_n = (bc < n) ? bc : n;
            const int rec_n = (rec_count > 0 && rec_count < eff_n) ? rec_count : eff_n;
            const double now = anim_now_s();
            Active* prev = sl.prev.load(std::memory_order_acquire);
            const bool prev_alive = prev && prev->state == state && !prev->finished.load(std::memory_order_acquire) &&
                                    prev->prep.load(std::memory_order_acquire) == 1;
            const float w_cur = compute_weight(*cur, now);
            const bool switching = cur->t_stop.load(std::memory_order_acquire) == 0.0 && prev_alive && w_cur < 0.999f;
            const float w = switching ? 1.0f : w_cur;
            reset_arm_helpers(*cur, frame, records, rec_n, frame_bytes, w, false);
        }
        cur->in_use.fetch_sub(1, std::memory_order_acq_rel);
        break;
    }
}

uint8_t on_cloth_job(void* job)
{
    void* reset_solver = nullptr;
    apply_job_frame(job, kPassCloth, &reset_solver);
    bool had_bit = false;
    bool did_reset = false;
    if (reset_solver) {
        did_reset = seh_solver_reset_begin(reset_solver, &had_bit);
        if (did_reset)
            g.cloth_resets.fetch_add(1, std::memory_order_relaxed);
    }
    const uint8_t ret = g.cloth_original(job);
    if (did_reset)
        seh_solver_reset_end(reset_solver, had_bit);
    // Clean arm helpers immediately after each 0x048B0590 pass so subsequent cloth/collision passes
    // collide the T-shirt sleeves against the exact same clean arm geometry that eval_pose skins.
    clean_arm_helpers_after_cloth(job);
    return ret;
}

uint8_t on_expr_job(void* job)
{
    // 0x0435EC20 is crmtMotionTree::Evaluate: it builds `frame` from scratch (overwriting anything
    // written beforehand). Run our pose + arm-helper reset IMMEDIATELY AFTER it finishes so cloth,
    // expressions (0x048B0590), and eval_pose all see our clean posed frame with zero idle bleed.
    const uint8_t ret = g.expr_original(job);
    apply_job_frame(job, kPassExpr);
    return ret;
}

std::string hex_of(const uint8_t handle[16])
{
    static const char* digits = "0123456789abcdef";
    std::string h(32, '0');
    for (int i = 0; i < 16; ++i) {
        h[2 * i] = digits[handle[i] >> 4];
        h[2 * i + 1] = digits[handle[i] & 15];
    }
    return h;
}

void retire(Active* a)
{
    if (!a)
        return;
    a->retired_at = now_s();
    g.retired.push_back(a);
}

void clear_hand_ik(Slot& sl)
{
    for (int side = 0; side < 2; ++side) {
        sl.hand_ik[side].dx.store(0.0f, std::memory_order_relaxed);
        sl.hand_ik[side].dy.store(0.0f, std::memory_order_relaxed);
        sl.hand_ik[side].dz.store(0.0f, std::memory_order_relaxed);
        sl.hand_ik[side].w.store(0.0f, std::memory_order_relaxed);
        sl.hand_ik[side].stamp.store(0.0, std::memory_order_release);
    }
}

void retire_slot(Slot& sl)
{
    clear_hand_ik(sl);
    {
        std::unique_lock lock(sl.frame_mtx);
        sl.last_frame = nullptr;
        sl.last_ch_idx = -1;
    }
    retire(sl.prev.exchange(nullptr, std::memory_order_acq_rel));
    retire(sl.cur.exchange(nullptr, std::memory_order_acq_rel));
}

void free_retired()
{
    // Both retire() (a->retired_at) and get_clip()/preloader (g.clip_used) record wall-clock now_s().
    // Using now_s() here avoids leaking retired Active objects across long game pauses.
    const double now = now_s();
    for (size_t i = 0; i < g.retired.size();) {
        Active* a = g.retired[i];
        if (now - a->retired_at > kFreeAfter && a->in_use.load(std::memory_order_acquire) == 0) {
            delete a;
            g.retired[i] = g.retired.back();
            g.retired.pop_back();
        } else {
            ++i;
        }
    }
    // Keep up to 384 clips cached in RAM (~45 MB covers the entire library) so emote switches never stall on disk I/O
    {
        std::lock_guard lk(g.clips_mtx);
        if (g.clips.size() > 384) {
            for (auto it = g.clips.begin(); it != g.clips.end();) {
                if (g.clips.size() > 384 && now - g.clip_used[it->first] > 300.0) {
                    g.clip_used.erase(it->first);
                    it = g.clips.erase(it);
                } else {
                    ++it;
                }
            }
        }
    }
}

std::shared_ptr<const Clip> get_clip(const std::string& name, std::string& err)
{
    const double t = now_s();
    {
        std::lock_guard lk(g.clips_mtx);
        if (auto it = g.clips.find(name); it != g.clips.end()) {
            g.clip_used[name] = t;
            return it->second;
        }
    }
    // Disk I/O + decode run completely outside g.clips_mtx
    auto c = std::make_shared<Clip>();
    for (const std::wstring& dir : g.poses_dirs) {
        const std::wstring path = dir + std::wstring(name.begin(), name.end()) + L".vian";
        err.clear();
        if (c->load(path.c_str(), err)) {
            std::lock_guard lk(g.clips_mtx);
            auto [it, inserted] = g.clips.emplace(name, c);
            g.clip_used[name] = t;
            return it->second;
        }
        if (err != "file not found")
            return nullptr;
        *c = Clip{};
    }
    return nullptr;
}

DWORD WINAPI clip_preloader_proc(LPVOID)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    int loaded = 0;
    for (const std::wstring& dir : g.poses_dirs) {
        if (g.preload_stop.load(std::memory_order_acquire))
            break;
        WIN32_FIND_DATAW fd{};
        HANDLE h = FindFirstFileW((dir + L"*.vian").c_str(), &fd);
        if (h == INVALID_HANDLE_VALUE)
            continue;
        do {
            if (g.preload_stop.load(std::memory_order_acquire))
                break;
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
                continue;
            const std::wstring wname(fd.cFileName);
            if (wname.size() <= 5)
                continue;
            std::string name;
            name.reserve(wname.size() - 5);
            bool ascii_ok = true;
            for (size_t i = 0; i + 5 < wname.size(); ++i) {
                if (wname[i] > 127) {
                    ascii_ok = false;
                    break;
                }
                name.push_back(static_cast<char>(wname[i]));
            }
            if (!ascii_ok || name.empty())
                continue;
            bool exists = false;
            {
                std::lock_guard lk(g.clips_mtx);
                exists = (g.clips.find(name) != g.clips.end());
            }
            if (exists)
                continue;
            auto c = std::make_shared<Clip>();
            std::string err;
            const std::wstring full = dir + wname;
            if (c->load(full.c_str(), err)) {
                std::lock_guard lk(g.clips_mtx);
                if (g.clips.emplace(name, c).second) {
                    g.clip_used[name] = now_s();
                    ++loaded;
                }
            }
            Sleep(1);
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    if (!g.preload_stop.load(std::memory_order_acquire))
        g.preload_done_cnt.store(loaded, std::memory_order_release);
    return 0;
}

bool parse_handle(const std::string& hex, uint8_t out[16])
{
    if (hex.size() != 32)
        return false;
    auto nib = [](char c) {
        return c >= '0' && c <= '9' ? c - '0' : (c >= 'a' && c <= 'f' ? c - 'a' + 10 : (c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1));
    };
    for (int i = 0; i < 16; ++i) {
        const int hi = nib(hex[2 * i]), lo = nib(hex[2 * i + 1]);
        if (hi < 0 || lo < 0)
            return false;
        out[i] = static_cast<uint8_t>(hi * 16 + lo);
    }
    return true;
}

Slot* slot_of(const uint8_t handle[16])
{
    for (Slot& sl : g.slots) {
        Active* a = sl.cur.load(std::memory_order_acquire);
        if (a && std::memcmp(a->handle, handle, 16) == 0)
            return &sl;
    }
    return nullptr;
}

void play(const std::string& clip_name, const std::string& hex, bool from_loop, bool sync, bool keep_phase, bool is_player,
          const std::string& sync_clip = {}, bool fixed_facing = false, float blend_s = 0.0f)
{
    for (char c : clip_name)
        if (!((c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-')) {
            plog(VISE_LOG_WARN, "vi-emotes-pose: bad clip name");
            return;
        }
    uint8_t handle[16];
    if (clip_name.empty() || !parse_handle(hex, handle)) {
        plog(VISE_LOG_WARN, "vi-emotes-pose: bad clip name or ped handle");
        return;
    }
    std::string err;
    std::shared_ptr<const Clip> clip = get_clip(clip_name, err);
    if (!clip) {
        plog(VISE_LOG_WARN, "vi-emotes-pose: %s: %s", clip_name.c_str(), err.c_str());
        return;
    }
    void* ped = seh_handle_to_entity(g.handle_to_entity, handle);
    void* state = ped ? seh_ped_skeleton(g.ped_skeleton, ped) : nullptr;
    // A synced NPC whose skeleton is not streamed in yet (anim LOD / distance) gets a dormant slot:
    // tick_slot binds it in time with everyone the moment the skeleton appears. Rejecting it made the
    // script fall back to a GTA dance and retry every second, clearing its tasks each time (stuck still).
    const bool dormant_ok = !is_player && sync && is_valid_ptr(ped);
    if (!is_valid_ptr(state) && dormant_ok)
        state = nullptr;
    if (!is_valid_ptr(state) && !dormant_ok) {
        g.dg_reject.fetch_add(1, std::memory_order_relaxed);
        return;
    }
    Slot* sl = slot_of(handle);
    if (is_player && sl && sl != &g.slots[0]) {
        retire_slot(*sl);
        sl = nullptr;
    }
    if (!sl) {
        if (is_player) {
            sl = &g.slots[0];
        } else {
            // Reserve slot 0 strictly for the player; synced NPCs use slots 1..kSlots-1.
            const int start_i = sync ? 1 : 0;
            for (int i = start_i; i < kSlots; ++i) {
                Active* cur = g.slots[i].cur.load(std::memory_order_acquire);
                if (!cur) {
                    sl = &g.slots[i];
                    break;
                }
            }
        }
    }
    if (!sl) {
        plog(VISE_LOG_WARN, "vi-emotes-pose: %d peds are already posed", kSlots);
        g.dg_reject.fetch_add(1, std::memory_order_relaxed);
        return;
    }

    auto* a = new Active();
    a->clip_ref = clip;
    a->clip = clip.get();
    a->clip_name = clip_name;
    a->fixed_facing = fixed_facing;
    std::memcpy(a->handle, handle, 16);
    a->ped = ped;
    a->state = state;
    a->dormant_t = state ? 0.0 : now_s();
    a->skel_root_bone = seh_bone_index(g.bone_index, ped, joaat("SKEL_ROOT"));
    a->rb_arm[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ArmRoll"));
    a->rb_arm[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ArmRoll"));
    a->rb_fore[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ForeArmRoll"));
    a->rb_fore[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ForeArmRoll"));
    a->entry_bone.resize(clip->entries.size());
    int found = 0;
    for (size_t e = 0; e < clip->entries.size(); ++e) {
        int b = seh_bone_index(g.bone_index, ped, clip->entries[e].tag);
        if (b < 0 && clip->entries[e].alt_tag)
            b = seh_bone_index(g.bone_index, ped, clip->entries[e].alt_tag);
        a->entry_bone[e] = b;
        if (b >= 0)
            ++found;
    }
    const double now = anim_now_s();
    a->t_created = now;
    a->t_start = now - (from_loop ? clip->intro_duration() : 0.0);
    a->t_origin = a->t_start;
    Active* old = sl->cur.load(std::memory_order_acquire);
    if (keep_phase && old && old->clip) {
        // 1.0.59: the emote's timeline is (origin, origin_intro). A _move clip is the stand clip's loop with
        // the intro cut off (move frame 0 = stand frame loop_start), so the phase is carried in LOOP time:
        // phase = elapsed - origin_intro. 1.0.58 took elapsed - new_intro, which put stand -> walk of every
        // moving emote with an intro off by the whole intro (Peko Rap 2.37 s: the 0.6 s blend between two
        // unrelated poses = the jerks); walk -> stand was right only because origin_intro = new_intro there.
        const double origin = (old->t_origin > 0.0) ? old->t_origin : old->t_start;
        const double oi = (old->origin_intro >= 0.0) ? old->origin_intro : old->clip->intro_duration();
        a->t_origin = origin;
        a->origin_intro = oi;
        const double elapsed = std::fmax(0.0, now - origin);
        const double new_intro = clip->intro_duration();
        const double new_loop = (clip->frames > clip->loop_start && clip->fps > 0.0f)
                                    ? static_cast<double>(clip->frames - clip->loop_start) / clip->fps
                                    : 0.0;
        if (elapsed < oi) {
            if (std::fabs(new_intro - oi) < 1e-3) {
                a->t_start = origin; // same layout: go on with the intro
            } else {
                // still in the intro and the new clip has none (walking during the intro): the loop starts
                // now, and the timeline is re-anchored so the switch back lands on the same beat
                a->t_start = now - new_intro;
                a->t_origin = now - oi;
            }
        } else {
            const double phase = (new_loop > 1e-4) ? std::fmod(elapsed - oi, new_loop) : 0.0;
            a->t_start = now - (new_intro + phase);
        }
    } else if (sync) {
        // Same timing as another ped already doing this clip (or its _move variant if the player is walking).
        // Group emotes: a partner role (its own clip) takes the timing of the leader's clip, sync_clip.
        const std::string& match_name = sync_clip.empty() ? clip_name : sync_clip;
        const std::string move_name = match_name + "_move";
        Active* move_match = nullptr;
        for (Slot& s2 : g.slots) {
            Active* o = s2.cur.load(std::memory_order_acquire);
            if (!o || o == a || o->t_stop.load() != 0)
                continue;
            if (o->clip_name == match_name) {
                a->t_start = o->t_start;
                a->t_origin = (o->t_origin > 0.0) ? o->t_origin : o->t_start;
                a->origin_intro = (o->origin_intro >= 0.0) ? o->origin_intro : o->clip->intro_duration();
                move_match = nullptr;
                break;
            }
            if (!move_match && o->clip_name == move_name && o->clip)
                move_match = o;
        }
        if (move_match && move_match->clip) {
            const double m_elapsed = std::fmax(0.0, now - move_match->t_start);
            const double m_intro = move_match->clip->intro_duration();
            const double m_loop = (move_match->clip->frames > move_match->clip->loop_start && move_match->clip->fps > 0.0f)
                                      ? static_cast<double>(move_match->clip->frames - move_match->clip->loop_start) / move_match->clip->fps
                                      : 0.0;
            double phase = 0.0;
            if (m_loop > 1e-4)
                phase = (m_elapsed >= m_intro) ? std::fmod(m_elapsed - m_intro, m_loop) : std::fmod(m_elapsed, m_loop);
            const double clip_loop = (clip->frames > clip->loop_start && clip->fps > 0.0f)
                                         ? static_cast<double>(clip->frames - clip->loop_start) / clip->fps
                                         : 0.0;
            if (clip_loop > 1e-4)
                phase = std::fmod(phase, clip_loop);
            a->t_start = now - (clip->intro_duration() + phase);
            a->t_origin = a->t_start;
        }
    }
    if (old) {
        // Inherit standing idle calibration from old so switch is prepared before frame 0
        // (zero height jump, zero 1-frame cloth/expression pop).
        // 1.0.62: reuse cached calibration whenever the immutable prefix covering used bones matches.
        if (old->state == state && old->prep.load(std::memory_order_acquire) == 1 &&
            old->bail.load(std::memory_order_relaxed) == 0) {
            std::unique_lock lock(old->mtx);
            int cur_bc = 0;
            if (seh_check_prefix(static_cast<const uint8_t*>(state), old->prefix_grps, old->prefix_cnt,
                                 old->used_max_bone + 1, &cur_bc) &&
                prepare_from_cached(*a, *old))
                a->prep.store(1, std::memory_order_release);
        }
        // blend from the clip the ped is doing now (1.0.56: the script may ask a longer one, e.g. the 0.6 s
        // walk <-> stand switch of moving emotes)
        const float bl = (blend_s > 0.0f) ? std::fmax(0.05f, std::fmin(1.5f, blend_s)) : kBlendSwitch;
        a->blend_in = bl;
        // the old clip stays at full weight while the new one blends in over it, then fades
        if (old->t_stop.load() == 0)
            old->t_stop.store(now + bl, std::memory_order_release);
    }
    const int index = static_cast<int>(sl - g.slots);
    Active* replaced_prev = nullptr;
    {
        std::unique_lock lock(sl->frame_mtx);
        if (old)
            replaced_prev = sl->prev.exchange(old, std::memory_order_acq_rel);
        sl->last_frame = nullptr;
        sl->last_ch_idx = -1;
        clear_hand_ik(*sl);
        sl->cur.store(a, std::memory_order_release);
    }
    if (replaced_prev)
        retire(replaced_prev);
    if (index + 1 > g.slot_hi.load(std::memory_order_relaxed))
        g.slot_hi.store(index + 1, std::memory_order_release);
    if (index == 0)
        plog(VISE_LOG_INFO, "vi-emotes-pose: play %s on slot %d (%u frames, intro %u), %d of %zu bones found", clip_name.c_str(),
             index, clip->frames, clip->loop_start, found, clip->entries.size());
}

void stop_slot(Slot& sl)
{
    clear_hand_ik(sl);
    Active* a = sl.cur.load(std::memory_order_acquire);
    if (a && a->t_stop.load() == 0) {
        a->t_stop.store(anim_now_s(), std::memory_order_release);
        a->t_stop_wall.store(now_s(), std::memory_order_release);
    }
}

void tick_slot(Slot& sl, int index, bool& logged)
{
    const double anow = anim_now_s();
    const double wnow = now_s();
    Active* prev = sl.prev.load(std::memory_order_acquire);
    if (prev && (prev->finished.load() || (prev->t_stop.load() > 0 && anow - prev->t_stop.load() > 2.0) ||
                 (prev->t_stop_wall.load() > 0 && wnow - prev->t_stop_wall.load() > 1.5)))
        retire(sl.prev.exchange(nullptr, std::memory_order_acq_rel));
    Active* a = sl.cur.load(std::memory_order_acquire);
    if (!a)
        return;
    if (a->finished.load(std::memory_order_acquire) || (a->t_stop.load() > 0 && anow - a->t_stop.load() > 2.0) ||
        (a->t_stop_wall.load() > 0 && wnow - a->t_stop_wall.load() > 1.5)) {
        retire_slot(sl); // done, or the ped is no longer posed (gone, in a car...)
        if (index == 0)
            plog(VISE_LOG_INFO, "vi-emotes-pose: stopped");
        return;
    }
    // The ped can change its skeleton on LOD upgrade/downgrade or lose it when streamed out.
    // If a new valid skeleton exists while still playing, rebind seamlessly in-sync instead of
    // dropping the NPC into a frozen stand-still state.
    void* ped = seh_handle_to_entity(g.handle_to_entity, a->handle);
    void* st = ped ? seh_ped_skeleton(g.ped_skeleton, ped) : nullptr;
    if (!is_valid_ptr(st))
        st = nullptr;
    // NEVER keep posing a.state when the handle no longer resolves: a despawned ped's skeleton is freed
    // and its memory reused, and writing poses into it corrupts the heap (1.0.21 crash, no log line).
    // An unresolved handle goes dormant below (state == nullptr never matches a job).
    const bool dormant = a->state == nullptr;
    // 1.0.63 diag: log every bone-count change of the player's skeleton (902 <-> 904 = slung weapon
    // bones added/removed by the game), so the log shows exactly when the weapon object goes away.
    if (index == 0) {
        const int bc_now = st ? seh_bone_count(static_cast<const uint8_t*>(st)) : 0;
        if (bc_now != sl.dbg_bc) {
            if (sl.dbg_bc != 0 || bc_now == 0)
                plog(VISE_LOG_INFO, "vi-emotes-pose: slot 0 bone count %d -> %d (%s, t=%.2fs)", sl.dbg_bc, bc_now,
                     a->clip_name.c_str(), anow - a->t_start);
            sl.dbg_bc = bc_now;
        }
    }
    if (st != a->state) {
        const bool stopping = a->t_stop.load(std::memory_order_acquire) > 0;
        // Skeleton gone (anim LOD drop / streamed out), or the handle briefly not resolving to a ped
        // while the player moves (LOD swap): keep the slot, dormant and in sync, instead of `lost`
        // (which dropped NPCs to a GTA dance and re-recruited them a second later). A ped that is
        // really gone is released by the script (it checks DOES_ENTITY_EXIST every pass); past
        // kDormantMax the slot reports `lost` anyway.
        // 1.0.61: allow a brief 2 s dormant grace on slot 0 too (vs kDormantMax for NPCs) so a
        // 1-frame skeleton/weapon swap does not cancel the player's emote.
        const double dorm_max = (index == 0) ? 2.0 : kDormantMax;
        if (!stopping && !st && a->clip_ref &&
            (!dormant || wnow - a->dormant_t < dorm_max)) {
            if (!dormant) {
                auto* nb = new Active();
                nb->clip_ref = a->clip_ref;
                nb->clip = a->clip;
                nb->clip_name = a->clip_name;
                nb->fixed_facing = a->fixed_facing;
                std::memcpy(nb->handle, a->handle, 16);
                nb->ped = is_valid_ptr(ped) ? ped : nullptr;
                nb->state = nullptr;
                nb->dormant_t = wnow;
                nb->t_start = a->t_start;
                nb->t_origin = a->t_origin;
                nb->origin_intro = a->origin_intro;
                nb->t_created = anow;
                nb->blend_in = 0.08f;
                {
                    std::unique_lock lock(sl.frame_mtx);
                    sl.last_frame = nullptr;
                    sl.last_ch_idx = -1;
                }
                retire(sl.prev.exchange(nullptr, std::memory_order_acq_rel));
                retire(sl.cur.exchange(nb, std::memory_order_acq_rel));
                g.dg_dormant.fetch_add(1, std::memory_order_relaxed);
            }
            return;
        }
        if (!stopping && is_valid_ptr(ped) && is_valid_ptr(st) && a->clip_ref) {
            auto* nb = new Active();
            nb->clip_ref = a->clip_ref;
            nb->clip = a->clip;
            nb->clip_name = a->clip_name;
            nb->fixed_facing = a->fixed_facing;
            std::memcpy(nb->handle, a->handle, 16);
            nb->ped = ped;
            nb->state = st;
            nb->skel_root_bone = seh_bone_index(g.bone_index, ped, joaat("SKEL_ROOT"));
            nb->rb_arm[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ArmRoll"));
            nb->rb_arm[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ArmRoll"));
            nb->rb_fore[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ForeArmRoll"));
            nb->rb_fore[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ForeArmRoll"));
            nb->entry_bone.resize(nb->clip->entries.size());
            for (size_t e = 0; e < nb->clip->entries.size(); ++e) {
                int b = seh_bone_index(g.bone_index, ped, nb->clip->entries[e].tag);
                if (b < 0 && nb->clip->entries[e].alt_tag)
                    b = seh_bone_index(g.bone_index, ped, nb->clip->entries[e].alt_tag);
                nb->entry_bone[e] = b;
            }
            nb->t_start = a->t_start;
            nb->t_origin = a->t_origin;
            nb->origin_intro = a->origin_intro;
            nb->rate.store(a->rate.load(std::memory_order_relaxed), std::memory_order_relaxed);
            nb->rate_driven = a->rate_driven;
            nb->t_created = anow;
            nb->blend_in = 0.08f;
            {
                std::unique_lock lock(sl.frame_mtx);
                sl.last_frame = nullptr;
                sl.last_ch_idx = -1;
            }
            retire(sl.prev.exchange(nullptr, std::memory_order_acq_rel));
            retire(sl.cur.exchange(nb, std::memory_order_acq_rel));
            if (index > 0)
                g.dg_rebind.fetch_add(1, std::memory_order_relaxed);
            else
                plog(VISE_LOG_INFO, "vi-emotes-pose: slot 0 skeleton rebound (bc=%d)", seh_bone_count(static_cast<const uint8_t*>(st)));
            return;
        }
        const std::string lost_hex = hex_of(a->handle);
        const std::string lost_clip = a->clip_name;
        if (index == 0)
            plog(VISE_LOG_INFO, "vi-emotes-pose: the ped's skeleton changed, stopping");
        retire_slot(sl);
        if (!stopping && index > 0) {
            g.dg_lost.fetch_add(1, std::memory_order_relaxed);
        }
        return;
    }
    if (dormant) {
        // still waiting for a skeleton: past dorm_max let the script fall back / stop
        const double dorm_max = (index == 0) ? 2.0 : kDormantMax;
        if (a->t_stop.load(std::memory_order_acquire) == 0 && wnow - a->dormant_t >= dorm_max) {
            const std::string lost_hex = hex_of(a->handle);
            const std::string lost_clip = a->clip_name;
            retire_slot(sl);
            if (index > 0) {
                g.dg_lost.fetch_add(1, std::memory_order_relaxed);
            } else {
                plog(VISE_LOG_WARN, "vi-emotes-pose: slot 0 skeleton missing for %.1fs, stopping", dorm_max);
            }
        }
        return;
    }
    const int prep_val = a->prep.load(std::memory_order_acquire);
    const double age = anow - a->t_created;
    {
        const int c = a->calls.load(std::memory_order_relaxed);
        if (c != a->dg_calls) {
            a->dg_calls = c;
            a->dg_prog_t = wnow;
        }
        const int sn = a->seen.load(std::memory_order_relaxed);
        if (sn != a->dg_seen) {
            a->dg_seen = sn;
            a->dg_seen_t = wnow;
        }
    }
    // Stale recovery (1.0.61: includes slot 0 so an in-place bone-count shift like 902 <-> 904
    // when equipping/slinging a long gun re-arms the player instead of silently bailing forever).
    if (a->t_stop.load(std::memory_order_acquire) == 0 && is_valid_ptr(ped) && st && a->clip_ref) {
        bool rearm = false;
        bool by_bc = false;
        int old_bc = 0, new_bc = 0;
        if (prep_val == 1) {
            std::unique_lock lk(a->mtx, std::try_to_lock);
            if (lk.owns_lock()) {
                old_bc = static_cast<int>(a->skel.parent.size());
                if (!seh_check_prefix(static_cast<const uint8_t*>(st), a->prefix_grps, a->prefix_cnt,
                                      a->used_max_bone + 1, &new_bc))
                    rearm = by_bc = true;
            }
        }
        const bool stale = (index > 0) && ((a->calls.load(std::memory_order_relaxed) > 0) ? (wnow - a->dg_prog_t > 1.5) : (age > 3.0));
        if (stale && prep_val >= 0)
            rearm = true;
        if (rearm && ((by_bc && wnow - sl.rearm_t > 0.25) || wnow - sl.rearm_t > 3.0)) {
            sl.rearm_t = wnow;
            auto* nb = new Active();
            nb->clip_ref = a->clip_ref;
            nb->clip = a->clip;
            nb->clip_name = a->clip_name;
            nb->fixed_facing = a->fixed_facing;
            std::memcpy(nb->handle, a->handle, 16);
            nb->ped = ped;
            nb->state = st;
            nb->skel_root_bone = seh_bone_index(g.bone_index, ped, joaat("SKEL_ROOT"));
            nb->rb_arm[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ArmRoll"));
            nb->rb_arm[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ArmRoll"));
            nb->rb_fore[0] = seh_bone_index(g.bone_index, ped, joaat("RB_L_ForeArmRoll"));
            nb->rb_fore[1] = seh_bone_index(g.bone_index, ped, joaat("RB_R_ForeArmRoll"));
            nb->entry_bone.resize(nb->clip->entries.size());
            for (size_t e = 0; e < nb->clip->entries.size(); ++e) {
                int b = seh_bone_index(g.bone_index, ped, nb->clip->entries[e].tag);
                if (b < 0 && nb->clip->entries[e].alt_tag)
                    b = seh_bone_index(g.bone_index, ped, nb->clip->entries[e].alt_tag);
                nb->entry_bone[e] = b;
            }
            nb->t_start = a->t_start;
            nb->t_origin = a->t_origin;
            nb->origin_intro = a->origin_intro;
            nb->rate.store(a->rate.load(std::memory_order_relaxed), std::memory_order_relaxed);
            nb->rate_driven = a->rate_driven;
            nb->t_created = anow;
            nb->blend_in = 0.08f;
            nb->dg_prog_t = wnow; // give the new one its own 1.5 s before it can count as stale
            {
                std::unique_lock lock(sl.frame_mtx);
                sl.last_frame = nullptr;
                sl.last_ch_idx = -1;
            }
            retire(sl.prev.exchange(nullptr, std::memory_order_acq_rel));
            retire(sl.cur.exchange(nb, std::memory_order_acq_rel));
            if (index > 0) {
                g.dg_rearm.fetch_add(1, std::memory_order_relaxed);
                if (by_bc)
                    g.dg_rearm_bc.fetch_add(1, std::memory_order_relaxed);
            } else {
                plog(VISE_LOG_INFO, "vi-emotes-pose: slot 0 re-armed (bone count %d -> %d)", old_bc, new_bc);
            }
            return;
        }
    }
    if (!a->reported.load() && (a->calls.load() > 0 || a->cloth_calls.load() > 0 || a->expr_calls.load() > 0 || (index == 0 && age > 1.5))) {
        std::unique_lock lock(a->mtx, std::try_to_lock);
        if (lock.owns_lock() && a->prep.load(std::memory_order_relaxed) != 0) {
            const int pv = a->prep.load(std::memory_order_relaxed);
            a->reported = true;
            if (index == 0 || pv != 1)
                plog(pv == 1 ? VISE_LOG_INFO : VISE_LOG_WARN, "vi-emotes-pose: slot %d: %s", index, a->note.c_str());
        } else if (index == 0 && age > 1.5 && a->calls.load() == 0 && prep_val == 0) {
            // Only timeout slot 0 (the player, always rendered). Off-screen NPCs are frustum-culled
            // by GTA VI until the camera turns toward them; keeping their slot armed ensures they
            // start dancing on the very first frame they enter view instead of standing frozen.
            a->reported = true;
            plog(VISE_LOG_WARN, "vi-emotes-pose: slot %d: the pose pass never ran for this skeleton", index);
        }
    }
    if (index == 0 && a->diff_ready.load(std::memory_order_acquire)) {
        std::unique_lock lock(a->mtx, std::try_to_lock);
        if (lock.owns_lock() && a->diff_ready.exchange(false, std::memory_order_acq_rel)) {
            plog(VISE_LOG_INFO, "vi-emotes-pose: %s: loop_diff %s", a->clip_name.c_str(), a->diff_report.c_str());
        }
    }
    if (!logged && g.log_t >= 5.0 && prep_val == 1) {
        logged = true;
        int busy = 0;
        for (Slot& s2 : g.slots)
            if (s2.cur.load())
                ++busy;
        const int npc_c = g.npc_cloth_hits.exchange(0, std::memory_order_relaxed);
        const int d24 = g.cloth_d2_4.exchange(0, std::memory_order_relaxed);
        const int smiss = g.cloth_sig_miss.exchange(0, std::memory_order_relaxed);
        const int crst = g.cloth_resets.exchange(0, std::memory_order_relaxed);
        plog(VISE_LOG_INFO, "vi-emotes-pose: %s: %d poses, %d expr, %d cloth, %d rot + %d pos written, %d without track, %d shared; %d peds posed (npc_cloth=%d d2_4=%d sig_miss=%d crst=%d mt_hlp=%.1fd/%.1fmm/s%.2f)",
             a->clip_name.c_str(), a->calls.load(), a->expr_calls.load(), a->cloth_calls.load(), a->written.load(), a->pos_written.load(),
             a->no_track.load(), a->shared.load(), busy, npc_c, d24, smiss, crst,
             a->mt_hlp_deg.load(std::memory_order_relaxed), a->mt_hlp_mm.load(std::memory_order_relaxed),
             a->mt_hlp_scl.load(std::memory_order_relaxed));
    }
}

bool seh_read_shop_toggle_arg(void* ctx, bool* out_open)
{
    __try {
        if (!is_valid_ptr(ctx))
            return false;
        const auto* bytes = static_cast<const uint8_t*>(ctx);
        const int32_t nargs = *reinterpret_cast<const int32_t*>(bytes + 0x10);
        if (nargs < 1)
            return false;
        const uint32_t* args = *reinterpret_cast<const uint32_t* const*>(bytes);
        if (!is_valid_ptr(args))
            return false;
        *out_open = (args[0] != 0u);
        return true;
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        return false;
    }
}

void on_shop_menu_toggled(void* ctx)
{
    bool open = false;
    if (seh_read_shop_toggle_arg(ctx, &open))
        g.shop_menu_open.store(open, std::memory_order_release);
    if (g.shop_toggle_original)
        g.shop_toggle_original(ctx);
}

bool check_fn(const GameFn& f, const char* name)
{
    if (std::memcmp(reinterpret_cast<const void*>(g.base + f.rva), f.start, sizeof(f.start)) != 0) {
        plog(VISE_LOG_WARN, "vi-emotes-pose: %s does not match game build 1.0.2.1", name);
        return false;
    }
    return true;
}

// ---- Lightweight cached XAudio2 SFX player for wheel UI clicks/open/close ----
class SfxPlayer {
    using XAudio2CreateFn = HRESULT(WINAPI*)(IXAudio2**, UINT32, XAUDIO2_PROCESSOR);
    std::mutex mtx_;
    IXAudio2* xa_ = nullptr;
    IXAudio2MasteringVoice* master_ = nullptr;
    IXAudio2SourceVoice* voice_ = nullptr;
    std::map<std::wstring, WavData> cache_;
    std::vector<uint8_t> cur_pcm_;
    bool tried_ = false;

    bool ensure_init() {
        if (xa_) return true;
        if (tried_) return false;
        tried_ = true;
        HMODULE mod = LoadLibraryW(L"xaudio2_9.dll");
        if (!mod) mod = LoadLibraryW(L"xaudio2_9redist.dll");
        if (!mod) return false;
        auto fn = reinterpret_cast<XAudio2CreateFn>(GetProcAddress(mod, "XAudio2Create"));
        if (!fn || FAILED(fn(&xa_, 0, XAUDIO2_DEFAULT_PROCESSOR)) || !xa_) { xa_ = nullptr; return false; }
        if (FAILED(xa_->CreateMasteringVoice(&master_))) { xa_->Release(); xa_ = nullptr; return false; }
        return true;
    }
public:
    void play(const std::wstring& path, float vol) {
        if (path.empty() || vol <= 0.001f) return;
        std::lock_guard<std::mutex> lk(mtx_);
        if (!ensure_init()) return;
        auto it = cache_.find(path);
        if (it == cache_.end()) {
            WavData w;
            if (!load_wav_file(path, w)) return;
            if (cache_.size() >= 32) cache_.clear();
            it = cache_.emplace(path, std::move(w)).first;
        }
        const WavData& w = it->second;
        if (voice_) { voice_->Stop(0); voice_->DestroyVoice(); voice_ = nullptr; }
        if (FAILED(xa_->CreateSourceVoice(&voice_, &w.fmt)) || !voice_) { voice_ = nullptr; return; }
        cur_pcm_ = w.pcm;
        XAUDIO2_BUFFER b{};
        b.AudioBytes = static_cast<UINT32>(cur_pcm_.size());
        b.pAudioData = cur_pcm_.data();
        b.Flags = XAUDIO2_END_OF_STREAM;
        voice_->SetVolume(std::fmax(0.0f, std::fmin(1.0f, vol)));
        if (FAILED(voice_->SubmitSourceBuffer(&b)) || FAILED(voice_->Start(0))) {
            voice_->DestroyVoice(); voice_ = nullptr;
        }
    }
    void shutdown() {
        std::lock_guard<std::mutex> lk(mtx_);
        if (voice_) { voice_->Stop(0); voice_->DestroyVoice(); voice_ = nullptr; }
        if (master_) { master_->DestroyVoice(); master_ = nullptr; }
        if (xa_) { xa_->Release(); xa_ = nullptr; }
        cache_.clear();
        cur_pcm_.clear();
        tried_ = false;
    }
};
SfxPlayer g_sfx;

// Makes the hook the first time and only enables it after that: a pose thread can still be inside the detour
// when the feature is switched off, so the trampoline has to stay.
bool hook_on(uint64_t rva, const uint8_t* expect, size_t expect_n, void* detour, void** orig_out, void*& target_out, const char* name)
{
    void* target = reinterpret_cast<void*>(g.base + rva);
    if (std::memcmp(target, expect, expect_n) != 0) {
        plog(VISE_LOG_WARN, "vi-emotes: %s is not what build 1.0.2.1 has there (another mod's hook, or another build)", name);
        return false;
    }
    if (!target_out) {
        if (MH_CreateHook(target, detour, orig_out) != MH_OK) {
            plog(VISE_LOG_WARN, "vi-emotes: MH_CreateHook failed for %s", name);
            return false;
        }
        target_out = target;
    }
    if (MH_EnableHook(target) != MH_OK) {
        plog(VISE_LOG_WARN, "vi-emotes: MH_EnableHook failed for %s", name);
        return false;
    }
    return true;
}

void hook_off(void* target)
{
    if (target)
        MH_DisableHook(target);
}

void handle_bytes(vi_pose::Handle16 h, uint8_t out[16])
{
    std::memcpy(out, &h.a, 8);
    std::memcpy(out + 8, &h.b, 8);
}

} // namespace

namespace vi_pose {

void set_folders(const std::vector<std::wstring>& poses_dirs)
{
    g.poses_dirs = poses_dirs;
    for (std::wstring& dir : g.poses_dirs)
        if (!dir.empty() && dir.back() != L'\\') dir += L'\\'; // file names are added right after it
}

bool init(uintptr_t game_base, const std::wstring& ini_path, LogFn log_fn)
{
    g_log_fn = log_fn;
    g_ready = false;
    g.base = static_cast<uint64_t>(game_base);
    if (!g.base) {
        plog(VISE_LOG_WARN, "vi-emotes: no game base address");
        return false;
    }
    if (!check_fn(kHandleToEntity, "handle_to_entity") || !check_fn(kPedSkeleton, "ped_skeleton_of") ||
        !check_fn(kBoneIndex, "bone_index") || !check_fn(kParentOf, "parent_of"))
        return false;

    g.handle_to_entity = reinterpret_cast<HandleToEntityFn*>(g.base + kHandleToEntity.rva);
    g.ped_skeleton = reinterpret_cast<PedSkeletonFn*>(g.base + kPedSkeleton.rva);
    g.bone_index = reinterpret_cast<BoneIndexFn*>(g.base + kBoneIndex.rva);
    g.parent_of = reinterpret_cast<ParentOfFn*>(g.base + kParentOf.rva);

    if (check_fn(kEntityToHandle, "entity_to_handle")) {
        g.entity_to_handle = reinterpret_cast<EntityToHandleFn*>(g.base + kEntityToHandle.rva);
        if (check_fn(kGetClosestPedBody, "get_closest_ped") && check_fn(kQueryPedGrid, "query_ped_grid")) {
            g.query_ped_grid = reinterpret_cast<QueryPedGridFn*>(g.base + kQueryPedGrid.rva);
            g.ped_grid_ready = true;
        }
        if (check_fn(kGetNearbyPedsBody, "entity_pools"))
            g.ped_pool_ready = true;
    }
    if (check_fn(kPauseTimerFn, "pause_timer") && check_fn(kPauseUserFn, "pause_user") && check_fn(kPauseSysFn, "pause_sys"))
        g.pause_flags_ready = true;
    if (check_fn(kAudioEngineFn, "audio_engine"))
        g.audio_pause_ready = true;
    if (check_fn(kShopEntryFn, "shop_entry") && check_fn(kShopExitFn, "shop_exit"))
        g.shop_hash_ready = true;
    if (check_fn(kUiStateFn, "ui_state"))
        g.ui_state_ready = true;

    g.ini_path = ini_path;
    load_arm_config();
    const bool audio_ok = g_music.available();

    if (!hook_on(kEvalPoseRva, kEvalPoseStart, sizeof(kEvalPoseStart),
                     reinterpret_cast<void*>(&on_eval_pose), reinterpret_cast<void**>(&g.original),
                     g_hook_eval_target, "eval_pose")) {
        return false;
    }

    const bool shop_ok = hook_on(kShopToggleRva, kShopToggleStart, sizeof(kShopToggleStart),
                                     reinterpret_cast<void*>(&on_shop_menu_toggled),
                                     reinterpret_cast<void**>(&g.shop_toggle_original),
                                     g_hook_shop_target, "shop_toggle");
    bool fast_ok = false, cloth_ok = false, expr_ok = false;
    if (check_fn(kEnqueuePose, "enqueue_pose")) {
        fast_ok = hook_on(kFastPoseJobRva, kFastPoseJobStart, sizeof(kFastPoseJobStart),
                              reinterpret_cast<void*>(&on_fast_pose_job), reinterpret_cast<void**>(&g.fast_pose_original),
                              g_hook_fast_target, "fast_pose_job");
        cloth_ok = hook_on(kClothJobRva, kClothJobStart, sizeof(kClothJobStart),
                               reinterpret_cast<void*>(&on_cloth_job), reinterpret_cast<void**>(&g.cloth_original),
                               g_hook_cloth_target, "cloth_job");
        expr_ok = hook_on(kExprJobRva, kExprJobStart, sizeof(kExprJobStart),
                              reinterpret_cast<void*>(&on_expr_job), reinterpret_cast<void**>(&g.expr_original),
                              g_hook_expr_target, "expr_job");
    }
    if (g.pause_flags_ready || g.audio_pause_ready) {
        g.pause_stop.store(false, std::memory_order_release);
        g.pause_thread = CreateThread(nullptr, 0, &pause_thread_proc, nullptr, 0, nullptr);
    }
    g.preload_stop.store(false, std::memory_order_release);
    g.preload_done_cnt.store(-1, std::memory_order_release);
    g.preload_thread = CreateThread(nullptr, 0, &clip_preloader_proc, nullptr, 0, nullptr);
    g_ready = true;
    plog(VISE_LOG_INFO, "vi-emotes: pose engine ready (eval_pose%s%s%s%s%s%s%s)",
         fast_ok ? ", fast_pose" : "", expr_ok ? ", expr" : "", cloth_ok ? ", cloth" : "",
         g.ped_grid_ready ? ", ped_grid" : "", audio_ok ? ", xaudio2" : "",
         g.pause_thread ? ", pause_watch" : "", (shop_ok || g.shop_hash_ready) ? ", shop_watch" : "");
    return true;
}

void shutdown()
{
    g_ready = false;
    g.preload_stop.store(true, std::memory_order_release);
    if (g.preload_thread) {
        WaitForSingleObject(g.preload_thread, 1000);
        CloseHandle(g.preload_thread);
        g.preload_thread = nullptr;
    }
    g.pause_stop.store(true, std::memory_order_release);
    if (g.pause_thread) {
        WaitForSingleObject(g.pause_thread, 500);
        CloseHandle(g.pause_thread);
        g.pause_thread = nullptr;
    }
    hook_off(g_hook_eval_target);
    hook_off(g_hook_fast_target);
    hook_off(g_hook_cloth_target);
    hook_off(g_hook_expr_target);
    hook_off(g_hook_shop_target);
    g_music.stop();
    for (Slot& sl : g.slots)
        retire_slot(sl);
    g.slot_hi.store(0, std::memory_order_release);
    free_retired(); // the rest is freed by the ticks after the next init: a pose thread may still hold it
    plog(VISE_LOG_INFO, "vi-emotes: pose engine off");
}

bool is_ready() { return g_ready; }

void tick(double dt, std::vector<Handle16>* out_stale)
{
    if (!g_ready) return;
    poll_engine_pause();
    g.last_resume_dt.exchange(-1.0, std::memory_order_acq_rel);
    g.last_reported_paused = g.paused.load(std::memory_order_acquire);

    // A shop's menu blocks the wheel; walking around inside a shop does not.
    uint32_t shop_hash = 0xFFFFFFFFu;
    if (g.shop_hash_ready && g.base)
        shop_hash = *reinterpret_cast<const volatile uint32_t*>(g.base + kCurrentShopHashRva);
    const bool in_shop = shop_hash != 0xFFFFFFFFu && shop_hash != 0u;
    if (g.last_reported_in_shop && !in_shop)
        g.shop_menu_open.store(false, std::memory_order_release);
    g.last_reported_in_shop = in_shop;
    g.last_reported_shop = g.shop_menu_open.load(std::memory_order_acquire);

    const int preloaded = g.preload_done_cnt.exchange(-1, std::memory_order_acq_rel);
    if (preloaded > 0)
        plog(VISE_LOG_INFO, "vi-emotes: %d clips read into memory", preloaded);

    g_music.tick();
    g.log_t += dt;
    bool logged = false;
    int new_hi = 0;
    for (int i = 0; i < kSlots; ++i) {
        tick_slot(g.slots[i], i, logged);
        if (g.slots[i].cur.load(std::memory_order_relaxed))
            new_hi = i + 1;
    }
    g.slot_hi.store(new_hi, std::memory_order_release);
    if (logged) g.log_t = 0;

    g.stale_t += dt;
    if (g.stale_t >= 1.0) {
        g.stale_t = 0;
        if (out_stale) {
            out_stale->clear();
            const double wnow = now_s();
            const double anow = anim_now_s();
            for (int i = 1; i < kSlots && out_stale->size() < 96; ++i) {
                Active* a = g.slots[i].cur.load(std::memory_order_acquire);
                if (!a || !a->state || a->t_stop.load(std::memory_order_relaxed) > 0) continue;
                const bool stale = a->calls.load(std::memory_order_relaxed) > 0
                                       ? (wnow - a->dg_prog_t > 1.0)
                                       : (anow - a->t_created > 2.0);
                if (stale) {
                    Handle16 h{};
                    std::memcpy(&h.a, a->handle, 8);
                    std::memcpy(&h.b, a->handle + 8, 8);
                    out_stale->push_back(h);
                }
            }
        }
    }
    free_retired();
}

bool play(Handle16 ped, const std::string& clip_name, const PlayOpts& opts)
{
    if (!g_ready || (!ped.a && !ped.b) || clip_name.empty()) return false;
    uint8_t raw[16];
    handle_bytes(ped, raw);
    if (opts.is_player) {
        static uint64_t last_ini_check_ms = 0;
        const uint64_t now_ms = GetTickCount64();
        if (now_ms - last_ini_check_ms >= 2000u) {
            last_ini_check_ms = now_ms;
            load_arm_config();
        }
        g.luau_paused.store(false, std::memory_order_release);
        poll_engine_pause();
        update_effective_pause();
    }
    ::play(clip_name, hex_of(raw), opts.from_loop, opts.sync, opts.keep_phase, opts.is_player,
           opts.sync_clip, opts.fixed_facing, opts.blend_s);
    return slot_of(raw) != nullptr;
}

void stop(Handle16 ped)
{
    if (!g_ready || (!ped.a && !ped.b)) return;
    uint8_t raw[16];
    handle_bytes(ped, raw);
    if (Slot* sl = slot_of(raw))
        stop_slot(*sl);
}

void stop_all()
{
    if (!g_ready) return;
    g.luau_paused.store(false, std::memory_order_release);
    poll_engine_pause();
    update_effective_pause();
    for (Slot& sl : g.slots)
        stop_slot(sl);
}

void set_rate(Handle16 ped, float rate)
{
    if (!g_ready || !(rate > 0.0f) || rate != rate) return;
    uint8_t raw[16];
    handle_bytes(ped, raw);
    if (Slot* sl = slot_of(raw)) {
        if (Active* cur = sl->cur.load(std::memory_order_acquire))
            cur->rate.store(std::fmax(0.25f, std::fmin(2.20f, rate)), std::memory_order_relaxed);
    }
}

void set_hand_ik(Handle16 ped, int side, float dr, float df, float dz, float weight)
{
    if (!g_ready) return;
    if (dr != dr || df != df || dz != dz || weight != weight) return;
    uint8_t raw[16];
    handle_bytes(ped, raw);
    Slot* sl = slot_of(raw);
    if (!sl) return;
    const double ts = anim_now_s();
    auto set_one = [&](int idx) {
        HandIKSlot& ik = sl->hand_ik[idx];
        ik.dx.store(std::fmax(-0.38f, std::fmin(0.38f, dr)), std::memory_order_relaxed);
        ik.dy.store(std::fmax(-0.38f, std::fmin(0.38f, df)), std::memory_order_relaxed);
        ik.dz.store(std::fmax(-0.38f, std::fmin(0.38f, dz)), std::memory_order_relaxed);
        ik.w.store(std::fmax(0.0f, std::fmin(1.0f, weight)), std::memory_order_relaxed);
        ik.stamp.store(ts, std::memory_order_release);
    };
    if (side == 0) set_one(0);
    else if (side == 1) set_one(1);
    else { set_one(0); set_one(1); }
}

void clear_hand_ik(Handle16 ped)
{
    if (!g_ready) return;
    uint8_t raw[16];
    handle_bytes(ped, raw);
    if (Slot* sl = slot_of(raw))
        ::clear_hand_ik(*sl);
}

bool probe_contact(Handle16 ped_a, Handle16 ped_b, const char* bone_a, const char* bone_b,
                   float t0, float t1, int n_pts, ProbeResult& out)
{
    out = ProbeResult{};
    if (!g_ready || !bone_a || !bone_b) return false;
    uint8_t ha[16], hb[16];
    handle_bytes(ped_a, ha);
    handle_bytes(ped_b, hb);
    Slot* sa = slot_of(ha);
    Slot* sb = slot_of(hb);
    Active* aa = sa ? sa->cur.load(std::memory_order_acquire) : nullptr;
    Active* ab = sb ? sb->cur.load(std::memory_order_acquire) : nullptr;
    if (!aa || !ab || !aa->clip || !ab->clip ||
        aa->prep.load(std::memory_order_acquire) != 1 || ab->prep.load(std::memory_order_acquire) != 1)
        return false;

    auto side_of = [](const char* bn) -> int {
        if (std::strstr(bn, "_L_")) return 0;
        if (std::strstr(bn, "_R_")) return 1;
        return -1;
    };
    const int side_a = side_of(bone_a);
    const int side_b = side_of(bone_b);
    void* pa = seh_handle_to_entity(g.handle_to_entity, ha);
    void* pb = seh_handle_to_entity(g.handle_to_entity, hb);
    const int idx_a = pa ? seh_bone_index(g.bone_index, pa, joaat(bone_a)) : -1;
    const int idx_b = pb ? seh_bone_index(g.bone_index, pb, joaat(bone_b)) : -1;
    if (idx_a < 0 || idx_b < 0) return false;

    const int n_req = std::clamp(n_pts, 1, 8);
    out.pts.reserve(static_cast<size_t>(n_req));
    for (int k = 0; k < n_req; ++k) {
        const float u = (n_req > 1) ? (static_cast<float>(k) / static_cast<float>(n_req - 1)) : 0.0f;
        const float tk = t0 + (t1 - t0) * u;
        V3 pos_a{}, pos_b{}, sh_a{}, sh_b{}, wr_a{}, wr_b{};
        bool ok_a = false, ok_b = false;
        {
            std::unique_lock lk(aa->mtx);
            if (k == 0) {
                out.skel_a = aa->rt.bones;
                if (!aa->rt.probe_arm_reach(aa->skel, side_a, out.rmin_a, out.rmax_a)) { out.rmin_a = out.rmax_a = 0.0f; }
            }
            ok_a = aa->rt.probe_bone_pos(*aa->clip, aa->skel, idx_a, tk, pos_a, side_a, &sh_a, &wr_a);
        }
        {
            std::unique_lock lk(ab->mtx);
            if (k == 0) {
                out.skel_b = ab->rt.bones;
                if (!ab->rt.probe_arm_reach(ab->skel, side_b, out.rmin_b, out.rmax_b)) { out.rmin_b = out.rmax_b = 0.0f; }
            }
            ok_b = ab->rt.probe_bone_pos(*ab->clip, ab->skel, idx_b, tk, pos_b, side_b, &sh_b, &wr_b);
        }
        if (!ok_a || !ok_b) return false;
        ProbeSample ps{};
        ps.t = tk;
        ps.ax = pos_a.x; ps.ay = pos_a.y; ps.az = pos_a.z;
        ps.bx = pos_b.x; ps.by = pos_b.y; ps.bz = pos_b.z;
        ps.sax = sh_a.x; ps.say = sh_a.y; ps.saz = sh_a.z;
        ps.sbx = sh_b.x; ps.sby = sh_b.y; ps.sbz = sh_b.z;
        ps.wax = wr_a.x; ps.way = wr_a.y; ps.waz = wr_a.z;
        ps.wbx = wr_b.x; ps.wby = wr_b.y; ps.wbz = wr_b.z;
        out.pts.push_back(ps);
    }
    out.ready = true;
    return true;
}

bool clip_exists(const std::string& clip_name)
{
    if (clip_name.empty()) return false;
    std::wstring wn(clip_name.begin(), clip_name.end());
    for (const auto& dir : g.poses_dirs) {
        const std::wstring full = dir + wn + L".vian";
        const DWORD attr = GetFileAttributesW(full.c_str());
        if (attr != INVALID_FILE_ATTRIBUTES && !(attr & FILE_ATTRIBUTE_DIRECTORY))
            return true;
    }
    return false;
}

void scan_peds(Handle16 player_ped, float cx, float cy, float cz, float radius, std::vector<Handle16>& out)
{
    out.clear();
    if (!g_ready || (!g.ped_grid_ready && !g.ped_pool_ready) || !g.entity_to_handle) return;
    uint8_t praw[16];
    handle_bytes(player_ped, praw);
    void* p_entity = seh_handle_to_entity(g.handle_to_entity, praw);
    std::vector<void*> ordered;
    ordered.reserve(1024);
    if (g.ped_grid_ready) {
        std::vector<void*> gpeds(1024);
        std::vector<float> gd2(1024);
        const int n_grid = seh_query_ped_grid(g.base, g.query_ped_grid, cx, cy, cz, radius, gpeds.data(), gd2.data(), 1024);
        std::vector<int> idx(static_cast<size_t>(n_grid));
        for (int i = 0; i < n_grid; ++i) idx[static_cast<size_t>(i)] = i;
        std::sort(idx.begin(), idx.end(), [&](int a, int b) { return gd2[static_cast<size_t>(a)] < gd2[static_cast<size_t>(b)]; });
        for (int i : idx) ordered.push_back(gpeds[static_cast<size_t>(i)]);
    }
    if (g.ped_pool_ready && p_entity) {
        std::vector<void*> ppeds(1024);
        const int n_pool = seh_scan_entity_ped_pool(g.base, p_entity, ppeds.data(), 1024);
        for (int i = 0; i < n_pool; ++i) ordered.push_back(ppeds[static_cast<size_t>(i)]);
    }
    std::vector<void*> seen;
    seen.reserve(ordered.size());
    for (void* p : ordered) {
        if (!p || p == p_entity) continue;
        if (std::find(seen.begin(), seen.end(), p) != seen.end()) continue;
        seen.push_back(p);
        uint8_t h[16];
        if (seh_entity_to_handle(g.entity_to_handle, p, h) && seh_handle_to_entity(g.handle_to_entity, h) == p) {
            Handle16 hh{};
            std::memcpy(&hh.a, h, 8);
            std::memcpy(&hh.b, h + 8, 8);
            out.push_back(hh);
            if (out.size() >= 768) break;
        }
    }
}

bool music_available() { return g_music.available(); }

bool music_play(const std::wstring& intro_wav, const std::wstring& loop_wav, bool should_loop, float volume)
{
    return g_music.play(intro_wav, loop_wav, should_loop, volume, g.paused.load(std::memory_order_acquire));
}

void music_set_volume(float volume) { g_music.set_volume(volume); }
void music_stop() { g_music.stop(); }

void set_external_paused(bool paused)
{
    g.luau_paused.store(paused, std::memory_order_release);
    update_effective_pause();
}

void sfx_play(const std::wstring& wav_path, float volume) { g_sfx.play(wav_path, volume); }

bool is_paused() { return g.paused.load(std::memory_order_acquire); }
bool is_shop_open() { return g.last_reported_shop; }

int active_slot_count()
{
    int n = 0;
    for (const Slot& sl : g.slots)
        if (sl.cur.load(std::memory_order_relaxed)) ++n;
    return n;
}

} // namespace vi_pose
