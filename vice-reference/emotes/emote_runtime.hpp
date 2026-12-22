// VI Emotes' gameplay side: solo and walking dances, group dances with nearby people, people around joining in and
// the office chair. From its Kerosene add-on (https://github.com/skicarver522/VI-Emotes), MIT: see
// licenses/VIEmotes.txt.
#pragma once

#include "../sdk/inc/types.h"
#include "emote_catalog_data.hpp"
#include "pose_engine.hpp"

#include <string>
#include <vector>

namespace vi_rt {

struct Settings {
    bool music_enabled = true;
    float music_volume = 1.0f; // 0.25 .. 2.0
    bool wheel_sfx = true;
    bool party_mode = false;   // Y in the wheel
    bool party_auto = false;   // the trainer's row
    int party_radius = 25;     // metres
    int party_max = 100;       // people (VI Emotes allows 500; fewer keeps the frame rate)
    bool cancel_on_move = true;
    bool lock_rotation = true;
};

struct WheelPage {
    std::vector<int> emote_indices; // into catalog(), up to 8
};

struct AssetPaths {
    std::wstring rdr_dir; // icons and music, one folder per emote
    std::wstring ui_dir;  // pictures and sounds of the wheel
};

struct ToastState {
    std::string text;
    double until_t = 0.0;
};

bool init(const AssetPaths& paths); // after vi_pose::init; false when no emote was found
void shutdown();

Settings& settings();
const AssetPaths& paths();
const std::vector<vi_cat::EmoteDef>& catalog();
const std::vector<WheelPage>& wheel_pages();
void rebuild_wheel_pages();

void play_emote(int catalog_idx, bool from_sync = false);
void stop_emote(bool everyone = false);
void reset_unstuck();
void toggle_party_mode();
void set_party_mode(bool on);
void apply_music_volume();

int current_emote_idx();
bool is_emoting();
bool is_walking();
bool is_party_on();
int party_guest_count();
int group_partner_count();
double clock_now();
bool is_in_pause_grace();
bool is_wheel_blocked();

void show_toast(const std::string& msg, double duration_s = 2.6);
const ToastState& toast();
std::wstring ui_sfx_path(const char* name); // open, close, nav, page or play
void play_ui_sfx(const char* name);

void tick(double dt, bool wheel_open); // every frame, on the script fiber

std::wstring emote_icon_path(int catalog_idx); // empty when the emote has none

} // namespace vi_rt
