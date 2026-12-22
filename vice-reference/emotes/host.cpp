#include "host.h"
#include "canvas.h"
#include "emote_runtime.hpp"
#include "pack.h"
#include "platform.h"
#include "pose_engine.hpp"
#include "wheel_hud.hpp"
#include "../sdk/inc/natives.h"
#include "../src/core.h"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

namespace {

std::atomic<bool> g_want{false};
std::atomic<emotes::State> g_state{emotes::State::Off};
emotes::Frame g_frame; // script thread, like everything below that is not locked
bool g_running = false;
bool g_front = false;  // the game's window is in front

// ---- words ----
std::mutex g_text_lock;
std::string g_text_new[emote_text::Count];
std::atomic<bool> g_text_changed{false};
std::string g_text[emote_text::Count];

void take_texts() {
    if (!g_text_changed.exchange(false)) return;
    std::lock_guard<std::mutex> lock(g_text_lock);
    for (int i = 0; i < emote_text::Count; ++i) g_text[i] = g_text_new[i];
}

// ---- jobs ----
struct Job { void (*run)(void*); void* data; };
std::vector<Job> g_jobs;

// ---- weapon ----
constexpr Hash g_unarmed = 0xA2719263u;
Ped g_armed{}; // whose weapon was put away
Hash g_weapon = 0;

// ---- mouse ----
float g_hand_x = 0, g_hand_y = 0; // counts
bool g_raw_seen = false;
POINT g_cursor{};
int g_wheel_rest = 0;

// ---- files ----
bool has_file(const std::wstring& pattern) {
    WIN32_FIND_DATAW found;
    const HANDLE search = FindFirstFileW(pattern.c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return false;
    FindClose(search);
    return true;
}
// The asset pack is not part of the trainer: its own places, then where the original mod's installs put it.
std::wstring find_assets() {
    const std::wstring& mods = vhDir();
    for (const std::wstring& root : {mods + L"\\VIEmotes\\", mods + L"\\gta6-mod-sdk\\VIEmotes\\",
                                     mods + L"\\Kerosene\\addons\\io.github.vi-emotes\\", mods + L"\\..\\scripts\\vi_emotes\\"})
        if (has_file(root + L"poses\\*.vian")) return root;
    return {};
}
bool other_mod() {
    return GetModuleHandleW(L"VIEmotes.asi") || GetModuleHandleW(L"vi-emotes-pose.asi");
}

emotes::State load() {
    if (other_mod()) return emotes::State::OtherMod;
    const std::wstring root = find_assets();
    if (root.empty()) return emotes::State::NoFiles;
    if (!emotes::read_files(root)) return emotes::State::BadFiles; // before anything is hooked
    if (!vi_pose::init(reinterpret_cast<uintptr_t>(gameBase()), root + L"vi-emotes-pose.ini", &platform::log)) {
        vi_pose::shutdown(); // whatever was hooked before it gave up
        return emotes::State::Failed;
    }
    if (!canvas::start()) {
        vi_rt::shutdown();
        vi_pose::shutdown();
        return emotes::State::Failed;
    }
    vi_wheel::init();
    return emotes::State::On;
}

void unload() {
    vi_wheel::shutdown();
    vi_rt::shutdown();
    vi_pose::shutdown();
    canvas::stop();
}

double seconds() {
    static const double tick = [] { LARGE_INTEGER f; QueryPerformanceFrequency(&f); return 1.0 / double(f.QuadPart); }();
    LARGE_INTEGER now;
    QueryPerformanceCounter(&now);
    return double(now.QuadPart) * tick;
}

void wheel_main() {
    double last = 0;
    bool was_in_world = false;
    for (;;) {
        const bool want = g_want;
        if (want && !g_running) {
            take_texts();
            const emotes::State result = load();
            g_running = result == emotes::State::On;
            if (!g_running) g_want = false;
            g_state = result;
            last = seconds();
            was_in_world = false;
        } else if (!want && g_running) {
            unload();
            g_running = false;
            g_state = emotes::State::Off;
        } else if (!want && g_state == emotes::State::Loading) {
            g_state = emotes::State::Off; // switched off again before it began
        }
        if (!g_running) {
            scriptWait(100);
            continue;
        }
        take_texts();
        DWORD process = 0;
        const HWND front = GetForegroundWindow();
        g_front = front && GetWindowThreadProcessId(front, &process) && process == GetCurrentProcessId();
        const double now = seconds(), dt = (std::max)(0.0, now - last);
        last = now;
        if (was_in_world && !g_frame.in_world) vi_rt::stop_emote(true); // loading, or changing characters
        was_in_world = g_frame.in_world;
        vi_wheel::tick(dt, g_frame.busy || !g_frame.in_world);
        vi_rt::tick(dt, vi_wheel::is_open());
        scriptWait(0);
    }
}

// Loading a model takes frames; it has a fiber of its own so that the dances go on meanwhile.
void jobs_main() {
    for (;;) {
        while (!g_jobs.empty()) {
            const Job job = g_jobs.front();
            g_jobs.erase(g_jobs.begin());
            job.run(job.data);
        }
        scriptWait(g_running ? 0 : 100);
    }
}

} // namespace

namespace platform {

void log(int level, const char* line) { vhLog("%s%s", level == info ? "" : level == warning ? "warning: " : "error: ", line); }

const char* text(emote_text::Id id) { return g_text[id].empty() ? emote_text::source[id] : g_text[id].c_str(); }

bool key(int vk) { return g_front && keyDownRaw(vk); }

bool spawn(uint64_t model, Vector3 at, Object& out) { return spawnObject(model, at, &out) && out.valid(); }

void remove(Object object) {
    if (!object.valid() || !ENTITY::DOES_ENTITY_EXIST(object)) return;
    ENTITY::SET_ENTITY_AS_MISSION_ENTITY(object, TRUE, TRUE);
    alignas(16) Entity copy = object;
    ENTITY::DELETE_ENTITY(reinterpret_cast<Any>(&copy));
}

void holster(Ped ped) {
    Hash held = 0;
    if (!nativeExists(0x465FE2ABC5781BB4ull) || !nativeExists(0xAB6883F352096D4Dull) ||
        !WEAPON::GET_CURRENT_PED_WEAPON(ped, reinterpret_cast<Any>(&held), 0, FALSE) || !held || held == g_unarmed)
        return;
    g_armed = ped;
    g_weapon = held;
    WEAPON::SET_CURRENT_PED_WEAPON(ped, g_unarmed, TRUE, 0, FALSE, FALSE, 4);
}
void draw_again(Ped ped) {
    const Hash weapon = g_weapon;
    g_weapon = 0;
    if (!weapon || ped != g_armed || !ENTITY::DOES_ENTITY_EXIST(ped) || ENTITY::IS_ENTITY_DEAD(ped)) return;
    if (nativeExists(0x770BD74372134FD0ull) && WEAPON::HAS_PED_GOT_WEAPON(ped, weapon, 0, FALSE))
        WEAPON::SET_CURRENT_PED_WEAPON(ped, weapon, TRUE, 0, FALSE, FALSE, 4);
}

void post(void (*job)(void*), void* data) { g_jobs.push_back({job, data}); }

void mouse_reset() {
    long dx, dy;
    int wheel;
    watchMouseTake(dx, dy, wheel);
    g_hand_x = g_hand_y = 0;
    g_raw_seen = false;
    g_wheel_rest = 0;
    GetCursorPos(&g_cursor);
}

Mouse mouse() {
    constexpr float enough = 50, most = 180; // counts: past `most` only the direction changes
    long dx = 0, dy = 0;
    int wheel = 0;
    Mouse out;
    watchMouseTake(dx, dy, wheel);
    if (!g_front) return out;
    POINT cursor{};
    if (dx || dy) g_raw_seen = true;
    else if (!g_raw_seen && GetCursorPos(&cursor)) { // a game that does not read raw input: the pointer itself
        dx = cursor.x - g_cursor.x;
        dy = cursor.y - g_cursor.y;
        g_cursor = cursor;
    }
    out.moved = dx || dy;
    g_hand_x += static_cast<float>(dx);
    g_hand_y += static_cast<float>(dy);
    const float length = std::hypot(g_hand_x, g_hand_y);
    if (length > most) {
        g_hand_x *= most / length;
        g_hand_y *= most / length;
    }
    out.x = g_hand_x / enough;
    out.y = -g_hand_y / enough;
    g_wheel_rest += wheel;
    out.notches = g_wheel_rest / WHEEL_DELTA;
    g_wheel_rest -= out.notches * WHEEL_DELTA;
    return out;
}

} // namespace platform

namespace emotes {

void start(HMODULE self) {
    scriptRegister(self, wheel_main);
    scriptRegister(self, jobs_main);
}

void want(bool on) {
    g_want = on;
    if (on && !g_running) g_state = State::Loading;
}
State state() { return g_state; }
int read_files(const std::wstring& root) {
    vi_pose::set_folders({root + L"poses\\"});
    vi_rt::init({root + L"rdr\\", root + L"ui\\"});
    return static_cast<int>(vi_rt::catalog().size());
}
State check() { return other_mod() ? State::OtherMod : find_assets().empty() ? State::NoFiles : State::Off; }

void frame(const Frame& now) { g_frame = now; }

void party(int metres) {
    auto& settings = vi_rt::settings();
    settings.party_auto = metres > 0;
    settings.party_radius = metres > 0 ? metres : 25;
    if (!metres && g_running && vi_rt::is_party_on()) vi_rt::set_party_mode(false);
}

void music(float volume) {
    auto& settings = vi_rt::settings();
    settings.music_enabled = volume > 0;
    if (volume > 0) settings.music_volume = volume;
    if (!g_running) return;
    if (volume > 0) vi_rt::apply_music_volume();
    else vi_pose::music_stop();
}

bool stop_dancing() {
    if (!g_running || !(vi_rt::is_emoting() || vi_rt::is_party_on())) return false;
    vi_rt::stop_emote(true);
    return true;
}

void text(int id, const char* utf8) {
    if (id < 0 || id >= emote_text::Count || !utf8) return;
    {
        std::lock_guard<std::mutex> lock(g_text_lock);
        g_text_new[id] = utf8;
    }
    g_text_changed = true;
}

int pack(int order, uint64_t& done, uint64_t& total) {
    if (order == emote_pack::Look) {
        done = ::pack::already_here(::pack::release, vhDir());
        total = ::pack::release.size;
        return check() == State::NoFiles ? emote_pack::Missing : emote_pack::Idle;
    }
    if (order == emote_pack::Start && check() == State::NoFiles) ::pack::start(::pack::release, vhDir());
    if (order == emote_pack::Cancel) ::pack::cancel();
    const auto now = ::pack::progress();
    done = now.done;
    total = now.total;
    return now.status;
}

} // namespace emotes
