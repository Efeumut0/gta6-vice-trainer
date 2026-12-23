#include "crash_report.h"
#include "session_log.h"

#include <Windows.h>
#include <DbgHelp.h>
#include <Psapi.h>
#include <algorithm>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <string>
#include <vector>

namespace crash_report {
namespace {
constexpr size_t line_size = 220, line_count = 48;
constexpr size_t kept_reports = 5;
char lines[line_count][line_size];
std::atomic<uint32_t> next_line{0};
wchar_t directory[MAX_PATH];
char trainer_version[32];
LPTOP_LEVEL_EXCEPTION_FILTER previous = nullptr;
std::atomic<bool> installed{false}, handling{false};
using WriteDump = BOOL(WINAPI*)(HANDLE, DWORD, HANDLE, MINIDUMP_TYPE, PMINIDUMP_EXCEPTION_INFORMATION,
    PMINIDUMP_USER_STREAM_INFORMATION, PMINIDUMP_CALLBACK_INFORMATION);
WriteDump write_dump = nullptr;
char report[32768]; // no heap: it may be what broke
size_t used = 0;

void put(const char* format, ...) {
    if (used + 2 >= sizeof(report)) return;
    va_list args;
    va_start(args, format);
    const int n = std::vsnprintf(report + used, sizeof(report) - used, format, args);
    va_end(args);
    if (n > 0) used = (std::min)(sizeof(report) - 1, used + static_cast<size_t>(n));
}
// "name.dll+0x1234": the file name only, never the path, which can hold the user's name.
void put_address(const char* label, uintptr_t address) {
    HMODULE module = nullptr;
    char path[MAX_PATH]{};
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(address), &module) && GetModuleFileNameA(module, path, MAX_PATH)) {
        const char* slash = std::strrchr(path, '\\');
        put("%s%s+0x%llX\r\n", label, slash ? slash + 1 : path,
            static_cast<unsigned long long>(address - reinterpret_cast<uintptr_t>(module)));
    } else put("%s0x%llX\r\n", label, static_cast<unsigned long long>(address));
}
void put_stack(const CONTEXT& start) {
    __try {
        CONTEXT context = start;
        for (int i = 0; i < 32 && context.Rip; ++i) {
            put_address("  ", context.Rip);
            DWORD64 base = 0;
            const auto entry = RtlLookupFunctionEntry(context.Rip, &base, nullptr);
            if (!entry) {
                context.Rip = *reinterpret_cast<const DWORD64*>(context.Rsp);
                context.Rsp += 8;
                continue;
            }
            void* handler_data = nullptr;
            DWORD64 frame = 0;
            RtlVirtualUnwind(UNW_FLAG_NHANDLER, base, context.Rip, entry, &context, &handler_data, &frame, nullptr);
        }
    } __except (EXCEPTION_EXECUTE_HANDLER) {
        put("  (the rest of the stack cannot be read)\r\n");
    }
}
void write_file(const wchar_t* path, const void* data, size_t size) {
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    DWORD written = 0;
    WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
    CloseHandle(file);
}
void write_report(EXCEPTION_POINTERS* info) {
    SYSTEMTIME now{};
    GetLocalTime(&now);
    wchar_t base[MAX_PATH + 48], path[MAX_PATH + 64];
    swprintf_s(base, L"%s\\crash-%04u%02u%02u-%02u%02u%02u", directory, now.wYear, now.wMonth, now.wDay, now.wHour,
        now.wMinute, now.wSecond);
    const auto& record = *info->ExceptionRecord;
    used = 0;
    put("GTA 6 Vice Trainer %s crash report\r\n%04u-%02u-%02u %02u:%02u:%02u\r\n\r\n", trainer_version, now.wYear,
        now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    put("Exception %08lX, thread %lu\r\n", record.ExceptionCode, GetCurrentThreadId());
    put_address("At ", reinterpret_cast<uintptr_t>(record.ExceptionAddress));
    if (record.ExceptionCode == EXCEPTION_ACCESS_VIOLATION && record.NumberParameters >= 2)
        put("%s address 0x%llX\r\n", record.ExceptionInformation[0] == 0 ? "Reading" :
            record.ExceptionInformation[0] == 1 ? "Writing" : "Running",
            static_cast<unsigned long long>(record.ExceptionInformation[1]));
    put("\r\nStack\r\n");
    put_stack(*info->ContextRecord);
    put("\r\nLast steps of the trainer, oldest first\r\n");
    const uint32_t end = next_line;
    for (uint32_t i = end > line_count ? end - static_cast<uint32_t>(line_count) : 0; i < end; ++i)
        put("  %.*s\r\n", static_cast<int>(line_size - 1), lines[i % line_count]);
    swprintf_s(path, L"%s.txt", base); // the text first: the dump is the part that can fail
    write_file(path, report, used);
    session_log::append("\r\n", 2);
    session_log::append(report, used); // whole, so that the one log tells the story
    swprintf_s(path, L"%s\\last.txt", directory);
    char name[64];
    const int length = std::snprintf(name, sizeof(name), "crash-%04u%02u%02u-%02u%02u%02u.txt", now.wYear, now.wMonth,
        now.wDay, now.wHour, now.wMinute, now.wSecond);
    write_file(path, name, static_cast<size_t>(length));
    if (!write_dump) return;
    swprintf_s(path, L"%s.dmp", base);
    const HANDLE file = CreateFileW(path, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return;
    MINIDUMP_EXCEPTION_INFORMATION exception{GetCurrentThreadId(), info, FALSE};
    write_dump(GetCurrentProcess(), GetCurrentProcessId(), file, MiniDumpNormal, &exception, nullptr, nullptr);
    CloseHandle(file);
}
void guarded_report(EXCEPTION_POINTERS* info) {
    __try { write_report(info); } __except (EXCEPTION_EXECUTE_HANDLER) {}
}
LONG WINAPI on_crash(EXCEPTION_POINTERS* info) {
    // Once: a second fault, or a filter that calls back into this one, goes straight on.
    if (handling.exchange(true)) return EXCEPTION_CONTINUE_SEARCH;
    if (info && info->ExceptionRecord && info->ContextRecord) guarded_report(info);
    const auto next = previous;
    return next && next != on_crash ? next(info) : EXCEPTION_CONTINUE_SEARCH;
}
}

void install(const std::filesystem::path& folder, const char* version) {
    if (installed) return;
    const auto place = folder / L"crashes";
    std::error_code error;
    std::filesystem::create_directories(place, error);
    if (error || place.native().size() >= MAX_PATH) return;
    wcscpy_s(directory, place.c_str());
    strcpy_s(trainer_version, version);
    // Only the newest few of our own reports stay.
    std::vector<std::filesystem::path> old;
    for (const auto& entry : std::filesystem::directory_iterator(place, error)) {
        const auto name = entry.path().filename().wstring();
        if (name.starts_with(L"crash-") && name.ends_with(L".txt")) old.push_back(entry.path());
    }
    std::ranges::sort(old);
    for (size_t i = 0; i + kept_reports < old.size(); ++i) {
        std::filesystem::remove(old[i], error);
        std::filesystem::remove(std::filesystem::path(old[i]).replace_extension(L".dmp"), error);
    }
    if (const HMODULE help = LoadLibraryExW(L"dbghelp.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32))
        write_dump = reinterpret_cast<WriteDump>(GetProcAddress(help, "MiniDumpWriteDump"));
    previous = SetUnhandledExceptionFilter(on_crash);
    installed = true;
}
void keep_alive() {
    if (!installed || handling) return;
    const auto current = SetUnhandledExceptionFilter(on_crash);
    if (current != on_crash) previous = current;
}
void remove() {
    if (!installed.exchange(false)) return;
    const auto current = SetUnhandledExceptionFilter(previous);
    if (current != on_crash) SetUnhandledExceptionFilter(current); // someone else's by now: leave it
}
void remember(std::string_view line) {
    char* slot = lines[next_line.fetch_add(1) % line_count];
    const size_t size = (std::min)(line.size(), line_size - 1);
    std::memcpy(slot, line.data(), size);
    slot[size] = 0;
}
bool take_last(char* name, size_t size) {
    if (!directory[0] || !size) return false;
    const auto path = std::filesystem::path(directory) / L"last.txt";
    std::string text;
    {
        std::ifstream input(path, std::ios::binary);
        if (!input) return false;
        std::getline(input, text);
    }
    std::error_code error;
    std::filesystem::remove(path, error);
    if (!text.starts_with("crash-")) return false;
    std::snprintf(name, size, "%s", text.c_str());
    return true;
}
}
