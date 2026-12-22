// The emote wheel must find its dances in the folder the download makes (mods\VIEmotes\poses, rdr, ui).
// emote_files_test.exe [a real VIEmotes folder]: reads every clip, icon and sound of it as well.
#include "../src/core.cpp"
#include "../emotes/host.h"
#include "../emotes/emote_runtime.hpp"
#include "../emotes/pose_core.hpp"
#include "../emotes/pose_engine.hpp"
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <set>

namespace fs = std::filesystem;
namespace {
int failures = 0;
void check(bool ok, const char* what, const std::string& which = {}) {
    if (ok) return;
    ++failures;
    std::printf("FAIL: %s %s\n", what, which.c_str());
}
std::set<std::string> clips_of(const vi_cat::EmoteDef& e) {
    std::set<std::string> names{e.pose, e.solo, e.jl_j2l.player, e.jl_j2l.partner, e.jl_l2j.player, e.jl_l2j.partner};
    for (const auto& role : e.group) names.insert(role.clip);
    if (e.walk && vi_pose::clip_exists(e.pose + "_move")) names.insert(e.pose + "_move");
    names.erase("");
    return names;
}
}

int wmain(int argc, wchar_t** argv) {
    const auto all = vi_cat::build_custom_emotes();
    const fs::path made = fs::temp_directory_path() / (L"emote_files_test_" + std::to_wstring(GetCurrentProcessId()));
    const std::wstring root = made.wstring() + L"\\";
    fs::create_directories(made / "poses");
    check(emotes::read_files(root) == 0, "an empty folder has no dances");
    for (const auto& e : all) std::ofstream(made / "poses" / (e.pose + ".vian")) << 'x';
    check(emotes::read_files(root) == static_cast<int>(all.size()), "every dance is found");
    vi_pose::set_folders({(made / "poses").wstring()}); // without the last backslash too
    check(vi_pose::clip_exists(all.front().pose), "a folder without its last backslash");
    std::error_code ignored;
    fs::remove_all(made, ignored);

    int read = 0, icons = 0, sounds = 0;
    if (argc > 1) {
        const std::wstring real = argv[1];
        check(emotes::read_files(real) == static_cast<int>(all.size()), "every dance is in the real folder");
        for (const char* name : {"open", "close", "nav", "page", "play"})
            check(fs::exists(vi_rt::ui_sfx_path(name)), "a wheel sound is there", name);
        for (size_t i = 0; i < vi_rt::catalog().size(); ++i) {
            const auto& e = vi_rt::catalog()[i];
            for (const std::string& name : clips_of(e)) {
                vip::Clip clip;
                std::string why;
                const bool ok = clip.load((real + L"poses\\" + std::wstring(name.begin(), name.end()) + L".vian").c_str(), why);
                check(ok && clip.frames > 0, "a clip can be read", name + ": " + why);
                read += ok;
            }
            const bool icon = !vi_rt::emote_icon_path(static_cast<int>(i)).empty();
            check(icon, "a picture is there", e.id);
            icons += icon;
            const std::wstring folder = vi_rt::paths().rdr_dir + std::wstring(e.id.begin(), e.id.end());
            if (e.intro_wav) check(fs::exists(folder + L"\\intro.wav"), "a sound is there", e.id + " intro");
            if (e.loop_wav) check(fs::exists(folder + L"\\loop.wav"), "a sound is there", e.id + " loop");
            sounds += e.intro_wav + e.loop_wav;
        }
    }
    std::printf("%zu dances, %d clips read, %d pictures, %d sounds, %d failures\n", all.size(), read, icons, sounds, failures);
    return failures != 0;
}
