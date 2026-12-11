#include "update_runner.h"
#include <cstdio>
#include <vector>

namespace {
struct Notice {
    update_feed::Event event;
    bool manual;
};

std::vector<Notice> notices;
bool unexpected_exit = false;

bool manual_check_joins_automatic(const std::filesystem::path& root, bool writes_result) {
    std::filesystem::create_directories(root);
    if (writes_result) std::ofstream(root / L"report-current").put('\n');
    notices.clear();
    unexpected_exit = false;
    update_runner::Runner runner;
    runner.configure(root / L"gta6-mod-sdk", GetModuleHandleW(nullptr));
    runner.start(false);
    runner.start(true);

    const auto deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < deadline && notices.empty() && !unexpected_exit) {
        runner.tick();
        Sleep(20);
    }
    const char* expected_phase = writes_result ? "current" : "failed";
    const bool passed = notices.size() == 1 && notices.front().manual &&
        notices.front().event.phase == expected_phase && unexpected_exit == !writes_result;
    std::printf("%s manual request received %s from the active check\n", passed ? "PASS" : "FAIL", expected_phase);
    return passed;
}

// Automatic updates off: the check scheduled 3 s after configure is skipped, and a check asked
// for (Download update) still runs.
bool automatic_checks_can_be_turned_off(const std::filesystem::path& root) {
    std::filesystem::create_directories(root);
    std::ofstream(root / L"report-current").put('\n');
    notices.clear();
    unexpected_exit = false;
    update_runner::Runner runner;
    runner.set_automatic([] { return false; });
    runner.configure(root / L"gta6-mod-sdk", GetModuleHandleW(nullptr));

    const auto quiet_until = GetTickCount64() + 6000;
    while (GetTickCount64() < quiet_until) {
        runner.tick();
        Sleep(20);
    }
    const bool skipped = notices.empty() && !unexpected_exit;

    runner.start(true);
    const auto deadline = GetTickCount64() + 10000;
    while (GetTickCount64() < deadline && notices.empty() && !unexpected_exit) {
        runner.tick();
        Sleep(20);
    }
    const bool manual = notices.size() == 1 && notices.front().manual &&
        notices.front().event.phase == "current" && !unexpected_exit;
    std::printf("%s scheduled check skipped with automatic updates off\n", skipped ? "PASS" : "FAIL");
    std::printf("%s requested check still runs with automatic updates off\n", manual ? "PASS" : "FAIL");
    return skipped && manual;
}
}

void host::log(victory_mod_log_level, const char*) { unexpected_exit = true; }

void menu::show_update(const update_feed::Event& event, bool manual) {
    notices.push_back({event, manual});
}

void menu::update_download(uint64_t, uint64_t) {}

int main() {
    const auto root = std::filesystem::temp_directory_path() /
        (L"vice-update-runner-" + std::to_wstring(GetCurrentProcessId()));
    const bool current = manual_check_joins_automatic(root / L"current", true);
    const bool failed = manual_check_joins_automatic(root / L"failure", false);
    const bool switched_off = automatic_checks_can_be_turned_off(root / L"automatic-off");
    std::filesystem::remove_all(root);
    return current && failed && switched_off ? 0 : 1;
}
