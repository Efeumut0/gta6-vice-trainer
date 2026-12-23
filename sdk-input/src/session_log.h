// One log per game start: gta6-mod-sdk\logs\2026-12-23_07-22-30.log. The menu, the game side (PlayerVitals.dll) and
// the trace all add to it as things happen, so it reads in order. Each DLL works out the same file name from the
// moment the game started. C++17, for PlayerVitals.dll.
#pragma once
#include <Windows.h>
#include <algorithm>
#include <cstdio>
#include <string>
#include <string_view>
#include <vector>

namespace session_log {
inline constexpr size_t kept_logs = 10;
inline constexpr LONGLONG max_size = 9 * 1024 * 1024; // Discord takes files up to 10 MB
inline HANDLE file = INVALID_HANDLE_VALUE;

inline std::wstring file_name() {
    FILETIME created{}, exited{}, kernel{}, user{}, local{};
    SYSTEMTIME at{};
    GetProcessTimes(GetCurrentProcess(), &created, &exited, &kernel, &user);
    FileTimeToLocalFileTime(&created, &local);
    FileTimeToSystemTime(&local, &at);
    wchar_t name[32]{};
    swprintf_s(name, L"%04u-%02u-%02u_%02u-%02u-%02u.log", at.wYear, at.wMonth, at.wDay, at.wHour, at.wMinute, at.wSecond);
    return name;
}

// Named by us: nothing else in the folder is ever deleted.
inline bool ours(std::wstring_view name) {
    constexpr std::wstring_view shape = L"0000-00-00_00-00-00.log";
    if (name.size() != shape.size()) return false;
    for (size_t i = 0; i < shape.size(); ++i)
        if (shape[i] == L'0' ? name[i] < L'0' || name[i] > L'9' : name[i] != shape[i]) return false;
    return true;
}

// `folder` is the SDK's own folder, which must exist already.
inline void open(const std::wstring& folder) {
    if (file != INVALID_HANDLE_VALUE) return;
    const std::wstring logs = folder + L"\\logs";
    CreateDirectoryW(logs.c_str(), nullptr);
    file = CreateFileW((logs + L"\\" + file_name()).c_str(), FILE_APPEND_DATA | FILE_READ_ATTRIBUTES,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
}

inline void trim(const std::wstring& folder) {
    const std::wstring logs = folder + L"\\logs\\";
    std::vector<std::wstring> names;
    WIN32_FIND_DATAW found{};
    const HANDLE search = FindFirstFileW((logs + L"*.log").c_str(), &found);
    if (search == INVALID_HANDLE_VALUE) return;
    do {
        if (ours(found.cFileName)) names.push_back(found.cFileName);
    } while (FindNextFileW(search, &found));
    FindClose(search);
    std::sort(names.begin(), names.end());
    for (size_t i = 0; i + kept_logs < names.size(); ++i) DeleteFileW((logs + names[i]).c_str());
}

// One write is one append, also between the DLLs. No heap: a crash report comes through here.
inline void append(const char* data, size_t size) {
    LARGE_INTEGER now{};
    if (file == INVALID_HANDLE_VALUE || !GetFileSizeEx(file, &now) || now.QuadPart + static_cast<LONGLONG>(size) > max_size) return;
    DWORD written = 0;
    WriteFile(file, data, static_cast<DWORD>(size), &written, nullptr);
}

inline void write(const char* source, std::string_view text) {
    if (file == INVALID_HANDLE_VALUE) return;
    SYSTEMTIME at{};
    GetLocalTime(&at);
    char start[40]{};
    std::snprintf(start, sizeof(start), "%02u:%02u:%02u.%03u %-5s ", at.wHour, at.wMinute, at.wSecond, at.wMilliseconds, source);
    std::string line = start;
    for (const char ch : text) line += ch == '\r' || ch == '\n' ? ' ' : ch;
    line += "\r\n";
    append(line.data(), line.size());
}
} // namespace session_log
