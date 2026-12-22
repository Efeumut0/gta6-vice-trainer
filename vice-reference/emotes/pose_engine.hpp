// Interface of VI Emotes' pose engine (skeleton, music and effect sounds). MIT, see licenses/VIEmotes.txt.
#pragma once
#include <cstdint>
#include <string>
#include <vector>

namespace vi_pose {

using LogFn = void (*)(int level, const char* msg); // 0=INFO, 1=WARN, 2=ERROR

struct PlayOpts {
    bool from_loop = false;
    bool sync = false;
    bool keep_phase = false;
    bool is_player = true;
    bool fixed_facing = false;
    std::string sync_clip;
    float blend_s = 0.0f; // blend from the clip the ped is doing now; 0 = the default
};

struct ProbeSample {
    float t = 0.0f;
    float ax = 0.0f, ay = 0.0f, az = 0.0f;
    float bx = 0.0f, by = 0.0f, bz = 0.0f;
    float sax = 0.0f, say = 0.0f, saz = 0.0f;
    float sbx = 0.0f, sby = 0.0f, sbz = 0.0f;
    float wax = 0.0f, way = 0.0f, waz = 0.0f;
    float wbx = 0.0f, wby = 0.0f, wbz = 0.0f;
};

struct ProbeResult {
    bool ready = false;
    int skel_a = 0;
    int skel_b = 0;
    float rmin_a = 0.0f, rmax_a = 0.0f;
    float rmin_b = 0.0f, rmax_b = 0.0f;
    std::vector<ProbeSample> pts;
};

struct Handle16 {
    uint64_t a = 0;
    uint64_t b = 0;
};

void set_folders(const std::vector<std::wstring>& poses_dirs); // where the clips are; before init
bool init(uintptr_t game_base,
          const std::wstring& ini_path,
          LogFn log_fn);
void shutdown();
bool is_ready();

// Call once per frame on the script/UI fiber; outputs stale NPC handles that need AI refresh.
void tick(double dt, std::vector<Handle16>* out_stale = nullptr);

bool play(Handle16 ped, const std::string& clip_name, const PlayOpts& opts);
void stop(Handle16 ped);
void stop_all();
void set_rate(Handle16 ped, float rate);
void set_hand_ik(Handle16 ped, int side, float dr, float df, float dz, float weight); // side: 0=L, 1=R, -1=both
void clear_hand_ik(Handle16 ped);
bool probe_contact(Handle16 ped_a, Handle16 ped_b, const char* bone_a, const char* bone_b,
                   float t0, float t1, int n_pts, ProbeResult& out);
bool clip_exists(const std::string& clip_name);

// Fast in-process GTA VI spatial ped grid + entity pool scan (closest first, excludes player_ped).
void scan_peds(Handle16 player_ped, float cx, float cy, float cz, float radius, std::vector<Handle16>& out);

// XAudio2 gapless pause-aware music player + cached UI SFX player.
bool music_available();
bool music_play(const std::wstring& intro_wav, const std::wstring& loop_wav, bool should_loop, float volume);
void music_set_volume(float volume);
void music_stop();
void set_external_paused(bool paused);
void sfx_play(const std::wstring& wav_path, float volume);

bool is_paused();
bool is_shop_open();
int active_slot_count();

} // namespace vi_pose
