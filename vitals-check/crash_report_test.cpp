// The parent runs this program again as a child that crashes, then reads what the child left behind.
#include "crash_report.h"
#include <Windows.h>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <iterator>
#include <string>
static void require(bool ok, int line) { if (!ok) { std::fprintf(stderr, "crash report check failed at line %d\n", line); std::exit(1); } }
#define REQUIRE(x) require(x, __LINE__)
static std::atomic<int> chained{0};
static LONG WINAPI game_filter(EXCEPTION_POINTERS*) { ExitProcess(chained == 0 ? 77 : 78); }
static LONG WINAPI late_filter(EXCEPTION_POINTERS*) { ExitProcess(79); }
int wmain(int argc, wchar_t** argv) {
    if (argc == 4) {
        SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOGPFAULTERRORBOX);
        SetUnhandledExceptionFilter(game_filter);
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
    int old = 0;
    for (const auto& entry : std::filesystem::directory_iterator(folder / L"crashes"))
        old += entry.path().filename().wstring().starts_with(L"crash-2020");
    REQUIRE(old == 4); // five reports in all, one of them the first new one
    crash_report::remove();
    std::error_code error;
    std::filesystem::remove_all(folder, error);
    std::puts("crash report checks passed");
}
