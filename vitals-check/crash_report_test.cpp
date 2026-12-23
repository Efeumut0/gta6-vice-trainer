// The parent runs this program again as a child that crashes, then reads what the child left behind.
#include "crash_report.h"
#include "session_log.h"
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
static const std::string text_block(10 * 1024 * 1024, 'x');
static void require(bool ok, int line) { if (!ok) { std::fprintf(stderr, "crash report check failed at line %d\n", line); std::exit(1); } }
#define REQUIRE(x) require(x, __LINE__)
static std::atomic<int> chained{0};
static LONG WINAPI game_filter(EXCEPTION_POINTERS*) { ExitProcess(chained == 0 ? 77 : 78); }
static LONG WINAPI late_filter(EXCEPTION_POINTERS*) { ExitProcess(79); }
int wmain(int argc, wchar_t** argv) {
    if (argc == 4) {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        SetUnhandledExceptionFilter(game_filter);
        session_log::open(argv[2]);
        session_log::write("game", "before\nthe crash");
        crash_report::install(argv[2], "9.9.9");
        for (int i = 0; i < 60; ++i) crash_report::remember("step " + std::to_string(i));
        if (argv[3][0] == L'2') { SetUnhandledExceptionFilter(late_filter); crash_report::keep_alive(); }
        *reinterpret_cast<volatile int*>(0x10) = 1;
        return 0;
    }
    const auto folder = std::filesystem::temp_directory_path() / (L"vice-crash-test-" + std::to_wstring(GetCurrentProcessId()));
    std::filesystem::create_directories(folder / L"crashes");
    for (int i = 0; i < 9; ++i) // old reports, trimmed to the newest five
        std::ofstream(folder / L"crashes" / (L"crash-2020010" + std::to_wstring(i) + L"-000000.txt")) << "old";
    wchar_t self[MAX_PATH]{};
    GetModuleFileNameW(nullptr, self, MAX_PATH);
    for (int round = 1; round <= 2; ++round) {
        std::wstring command = L"\"" + std::wstring(self) + L"\" child \"" + folder.wstring() + L"\" " + std::to_wstring(round);
        STARTUPINFOW startup{sizeof(startup)};
        PROCESS_INFORMATION child{};
        REQUIRE(CreateProcessW(self, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr, &startup, &child));
        REQUIRE(WaitForSingleObject(child.hProcess, 30000) == WAIT_OBJECT_0);
        DWORD code = 0;
        GetExitCodeProcess(child.hProcess, &code);
        CloseHandle(child.hProcess);
        CloseHandle(child.hThread);
        REQUIRE(code == (round == 1 ? 77u : 79u)); // whoever handled crashes before still does
        crash_report::install(folder, "9.9.9");
        char name[64]{};
        REQUIRE(crash_report::take_last(name, sizeof(name)));
        REQUIRE(!crash_report::take_last(name, sizeof(name)));
        const auto report = folder / L"crashes" / name;
        std::ifstream input(report, std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), {});
        REQUIRE(text.find("9.9.9") != text.npos && text.find("C0000005") != text.npos);
        REQUIRE(text.find("At crash_report_test.exe+0x") != text.npos && text.find("Writing address 0x10") != text.npos);
        REQUIRE(text.find("step 59") != text.npos && text.find("step 12\r") != text.npos && text.find("step 11\r") == text.npos);
        REQUIRE(text.find(":\\") == text.npos); // no folder names: they can hold the user's name
        REQUIRE(std::filesystem::file_size(std::filesystem::path(report).replace_extension(L".dmp")) > 1000);
    }
    // The session logs: each child left one, with its own line and the whole crash report in it.
    const auto logs = folder / L"logs";
    int session = 0;
    for (const auto& entry : std::filesystem::directory_iterator(logs)) {
        REQUIRE(session_log::ours(entry.path().filename().wstring()));
        std::ifstream input(entry.path(), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), {});
        REQUIRE(text.find(" game  before the crash\r\n") == 12 && text.find("Writing address 0x10") != text.npos && text.find("step 59") != text.npos);
        ++session;
    }
    REQUIRE(session >= 1); // two children started within one second share a name
    // Old ones go, other files stay, and two writers of one start share a file.
    for (int i = 0; i < 12; ++i)
        std::ofstream(logs / (L"2020-01-01_00-00-" + std::to_wstring(10 + i) + L".log")) << "old";
    std::ofstream(logs / L"mine.log") << "kept";
    session_log::open(folder.wstring());
    session_log::write("menu", "first");
    HANDLE first = std::exchange(session_log::file, INVALID_HANDLE_VALUE);
    session_log::open(folder.wstring());
    session_log::write("game", "second");
    std::swap(session_log::file, first);
    session_log::write("trace", "third");
    CloseHandle(first);
    session_log::trim(folder.wstring());
    std::vector<std::wstring> left;
    for (const auto& entry : std::filesystem::directory_iterator(logs)) left.push_back(entry.path().filename().wstring());
    REQUIRE(left.size() == session_log::kept_logs + 1);
    REQUIRE(std::ranges::find(left, L"mine.log") != left.end() && std::ranges::find(left, L"2020-01-01_00-00-10.log") == left.end());
    {
        std::ifstream input(logs / session_log::file_name(), std::ios::binary);
        const std::string text((std::istreambuf_iterator<char>(input)), {});
        const auto a = text.find(" menu  first\r\n"), b = text.find(" game  second\r\n"), c = text.find(" trace third\r\n");
        REQUIRE(a != text.npos && b != text.npos && c != text.npos && a < b && b < c);
    }
    session_log::append(text_block.data(), text_block.size()); // over the limit: not written
    REQUIRE(std::filesystem::file_size(logs / session_log::file_name()) < 4096);
    CloseHandle(session_log::file);
    int old = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder / L"crashes"))
        old += entry.path().filename().wstring().starts_with(L"crash-2020");
    REQUIRE(old == 4); // five reports in all, one of them the first new one
    crash_report::remove();
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    std::puts("crash report checks passed");
}
