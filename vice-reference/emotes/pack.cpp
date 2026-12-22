#include "pack.h"
#include "unzip.h"

#include <windows.h>
#include <bcrypt.h>
#include <winhttp.h>

#include <algorithm>
#include <atomic>
#include <cwchar>
#include <memory>
#include <mutex>
#include <vector>

#pragma comment(lib, "bcrypt.lib")

namespace pack {

const Source release = {
    L"github.com", INTERNET_DEFAULT_HTTPS_PORT, true,
    L"/skicarver522/VI-Emotes/releases/download/v2.0.1/VI-Emotes-v2.0.1.zip",
    L"VI-Emotes-v2.0.1.zip.part",
    594091764,
    "7812e1754d6a95b3b2e4d2173a0cd0e122dea43dd109e8db102c2d680005c652",
    "scripts/vi_emotes/",
    626000000,
};

namespace {

using emote_pack::Status;

std::atomic<int> g_status{emote_pack::Idle};
std::atomic<uint64_t> g_done{0}, g_total{0};
std::atomic<bool> g_cancel{false};

struct Task { Source source; std::wstring mods; HMODULE self; };

void show(Status status, uint64_t done, uint64_t total) {
    g_done = done;
    g_total = total;
    g_status = status;
}
// False when cancelled meanwhile.
bool pause_for(unsigned ms) {
    for (const ULONGLONG end = GetTickCount64() + ms; !g_cancel && GetTickCount64() < end;) Sleep(20);
    return !g_cancel;
}

struct File {
    HANDLE handle = INVALID_HANDLE_VALUE;
    File(const std::wstring& path, DWORD access, DWORD how)
        : handle(CreateFileW(path.c_str(), access, FILE_SHARE_READ, nullptr, how, FILE_ATTRIBUTE_NORMAL, nullptr)) {}
    ~File() { close(); }
    File(const File&) = delete;
    File& operator=(const File&) = delete;
    explicit operator bool() const { return handle != INVALID_HANDLE_VALUE; }
    void close() {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
        handle = INVALID_HANDLE_VALUE;
    }
    uint64_t size() const {
        LARGE_INTEGER n{};
        return GetFileSizeEx(handle, &n) ? static_cast<uint64_t>(n.QuadPart) : 0;
    }
    bool cut(uint64_t length) {
        LARGE_INTEGER at;
        at.QuadPart = static_cast<LONGLONG>(length);
        return SetFilePointerEx(handle, at, nullptr, FILE_BEGIN) && SetEndOfFile(handle);
    }
    bool write(const void* data, DWORD bytes) {
        DWORD wrote = 0;
        return WriteFile(handle, data, bytes, &wrote, nullptr) && wrote == bytes;
    }
};
Status write_error() {
    const DWORD error = GetLastError();
    return error == ERROR_DISK_FULL || error == ERROR_HANDLE_DISK_FULL ? emote_pack::NoSpace : emote_pack::NoWrite;
}

// Windows' own winhttp.dll by its full path: mod loaders often leave a stand-in of that name beside the game.
struct Http {
    HMODULE module = nullptr;
    decltype(&WinHttpOpen) open = nullptr;
    decltype(&WinHttpSetTimeouts) timeouts = nullptr;
    decltype(&WinHttpConnect) connect = nullptr;
    decltype(&WinHttpOpenRequest) request = nullptr;
    decltype(&WinHttpSendRequest) send = nullptr;
    decltype(&WinHttpReceiveResponse) receive = nullptr;
    decltype(&WinHttpQueryHeaders) header = nullptr;
    decltype(&WinHttpReadData) read = nullptr;
    decltype(&WinHttpCloseHandle) close = nullptr;

    bool load() {
        wchar_t path[MAX_PATH + 16];
        const UINT length = GetSystemDirectoryW(path, MAX_PATH);
        if (!length || length >= MAX_PATH) return false;
        wcscat_s(path, L"\\winhttp.dll");
        module = LoadLibraryExW(path, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
        const auto find = [&](auto& function, const char* name) {
            function = module ? reinterpret_cast<std::remove_reference_t<decltype(function)>>(GetProcAddress(module, name)) : nullptr;
            return function != nullptr;
        };
        return find(open, "WinHttpOpen") && find(timeouts, "WinHttpSetTimeouts") && find(connect, "WinHttpConnect") &&
            find(request, "WinHttpOpenRequest") && find(send, "WinHttpSendRequest") && find(receive, "WinHttpReceiveResponse") &&
            find(header, "WinHttpQueryHeaders") && find(read, "WinHttpReadData") && find(close, "WinHttpCloseHandle");
    }
    ~Http() { if (module) FreeLibrary(module); }
};
struct Handle {
    const Http& http;
    HINTERNET value;
    Handle(const Http& h, HINTERNET v) : http(h), value(v) {}
    ~Handle() { if (value) http.close(value); }
    Handle(const Handle&) = delete;
    Handle& operator=(const Handle&) = delete;
};

// One request for what is still missing. Downloading: the connection ended early, ask again.
Status fetch(const Http& http, HINTERNET connection, const Source& source, File& file, uint64_t& have, std::vector<uint8_t>& buffer) {
    Handle request(http, http.request(connection, L"GET", source.path, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                      source.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request.value) return emote_pack::Downloading;
    wchar_t range[64] = L"";
    if (have) swprintf_s(range, L"Range: bytes=%llu-\r\n", have);
    if (!http.send(request.value, have ? range : WINHTTP_NO_ADDITIONAL_HEADERS, have ? DWORD(-1) : 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !http.receive(request.value, nullptr))
        return emote_pack::Downloading;
    DWORD code = 0, bytes = sizeof(code);
    if (!http.header(request.value, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX, &code, &bytes,
                     WINHTTP_NO_HEADER_INDEX))
        return emote_pack::Downloading;
    wchar_t text[96] = L"";
    bytes = sizeof(text) - sizeof(wchar_t);
    if (code == 206) {
        unsigned long long from = 0, last = 0, whole = 0;
        if (!http.header(request.value, WINHTTP_QUERY_CONTENT_RANGE, WINHTTP_HEADER_NAME_BY_INDEX, text, &bytes, WINHTTP_NO_HEADER_INDEX) ||
            swscanf_s(text, L"bytes %llu-%llu/%llu", &from, &last, &whole) != 3 || from != have || whole != source.size)
            return emote_pack::WrongFile;
    } else if (code == 200) {
        if (!http.header(request.value, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX, text, &bytes, WINHTTP_NO_HEADER_INDEX) ||
            _wcstoui64(text, nullptr, 10) != source.size)
            return emote_pack::WrongFile; // a sign-in page of the network, or another file
        if (have && !file.cut(0)) return write_error(); // it sends everything again
        have = 0;
    } else if (code == 416) {
        if (!file.cut(0)) return write_error();
        have = 0;
        return emote_pack::Downloading;
    } else {
        // Too many requests and trouble at their end pass; a file that is not there does not.
        return code == 403 || code == 408 || code == 429 || code >= 500 ? emote_pack::Downloading : emote_pack::WrongFile;
    }
    show(emote_pack::Downloading, have, source.size);
    while (have < source.size) {
        if (g_cancel) return emote_pack::Stopped;
        DWORD got = 0;
        const auto most = static_cast<DWORD>((std::min<uint64_t>)(buffer.size(), source.size - have));
        if (!http.read(request.value, buffer.data(), most, &got) || !got) return emote_pack::Downloading;
        if (!file.write(buffer.data(), got)) {
            const Status error = write_error();
            file.cut(have);
            return error;
        }
        have += got;
        g_done = have;
    }
    return emote_pack::Finished;
}

Status download(const Source& source, const std::wstring& path) {
    File file(path, GENERIC_WRITE, OPEN_ALWAYS);
    if (!file) return write_error();
    uint64_t have = file.size();
    if (have > source.size) have = 0;
    if (!file.cut(have)) return write_error();
    show(emote_pack::Downloading, have, source.size);
    if (have == source.size) return emote_pack::Finished;

    Http http;
    if (!http.load()) return emote_pack::Failed;
    // Windows' proxy settings apply, except for the test's own server; https is never left for http on a redirect
    // (WinHTTP's own rule).
    Handle session(http, http.open(L"GTA6ViceTrainer", source.secure ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY : WINHTTP_ACCESS_TYPE_NO_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session.value) return emote_pack::Failed;
    http.timeouts(session.value, 10000, 10000, 10000, 15000);
    Handle connection(http, http.connect(session.value, source.host, source.port, 0));
    if (!connection.value) return emote_pack::Failed;

    constexpr int most_tries = 8;                // in a row without getting anywhere: about two minutes
    constexpr uint64_t some = 1u << 20;
    std::vector<uint8_t> buffer(256 * 1024);
    for (int tries = 0;;) {
        const uint64_t before = have;
        const Status result = fetch(http, connection.value, source, file, have, buffer);
        if (g_cancel) return emote_pack::Stopped;
        if (result != emote_pack::Downloading) return result;
        if (have >= before + some) tries = 0;
        if (++tries >= most_tries) return emote_pack::NoNetwork;
        show(emote_pack::Reconnecting, have, source.size);
        if (!pause_for(source.retry_ms * (std::min)(30u, 1u << (tries - 1)))) return emote_pack::Stopped;
    }
}

struct Hash {
    BCRYPT_ALG_HANDLE algorithm = nullptr;
    BCRYPT_HASH_HANDLE hash = nullptr;
    ~Hash() {
        if (hash) BCryptDestroyHash(hash);
        if (algorithm) BCryptCloseAlgorithmProvider(algorithm, 0);
    }
};
Status check(const Source& source, const std::wstring& path) {
    show(emote_pack::Checking, 0, source.size);
    File file(path, GENERIC_READ, OPEN_EXISTING);
    Hash sha;
    if (!file || BCryptOpenAlgorithmProvider(&sha.algorithm, BCRYPT_SHA256_ALGORITHM, nullptr, 0) < 0 ||
        BCryptCreateHash(sha.algorithm, &sha.hash, nullptr, 0, nullptr, 0, 0) < 0)
        return emote_pack::Damaged;
    std::vector<uint8_t> buffer(1 << 20);
    for (;;) {
        if (g_cancel) return emote_pack::Stopped;
        DWORD got = 0;
        if (!ReadFile(file.handle, buffer.data(), static_cast<DWORD>(buffer.size()), &got, nullptr)) return emote_pack::Damaged;
        if (!got) break;
        if (BCryptHashData(sha.hash, buffer.data(), got, 0) < 0) return emote_pack::Damaged;
        g_done += got;
    }
    uint8_t digest[32];
    if (BCryptFinishHash(sha.hash, digest, sizeof(digest), 0) < 0) return emote_pack::Damaged;
    std::string hex;
    for (const uint8_t byte : digest) {
        hex += "0123456789abcdef"[byte >> 4];
        hex += "0123456789abcdef"[byte & 15];
    }
    return hex == source.sha256 ? emote_pack::Finished : emote_pack::Damaged;
}

// The whole file in memory as the disk has it.
struct View {
    File file;
    HANDLE mapping = nullptr;
    const uint8_t* data = nullptr;
    explicit View(const std::wstring& path) : file(path, GENERIC_READ, OPEN_EXISTING) {
        if (file) mapping = CreateFileMappingW(file.handle, nullptr, PAGE_READONLY, 0, 0, nullptr);
        if (mapping) data = static_cast<const uint8_t*>(MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0));
    }
    ~View() {
        if (data) UnmapViewOfFile(data);
        if (mapping) CloseHandle(mapping);
    }
};

// Letters, digits and plain punctuation only, no way out of the folder.
bool safe(const std::string& name) {
    if (name.empty() || name.front() == '/' || name.find("..") != std::string::npos) return false;
    return std::all_of(name.begin(), name.end(), [](char c) { return c >= ' ' && c < 127 && !std::strchr("\\:*?\"<>|", c); });
}
bool folder(const std::wstring& path) { return CreateDirectoryW(path.c_str(), nullptr) || GetLastError() == ERROR_ALREADY_EXISTS; }

Status unpack(const Source& source, const std::wstring& path, const std::wstring& target) {
    View view(path);
    unzip::Archive archive;
    if (!view.data || !archive.open(view.data, view.file.size())) return emote_pack::Damaged;
    const std::string inside = source.inside;
    uint64_t total = 0;
    for (const auto& entry : archive.entries)
        if (entry.name.starts_with(inside)) total += entry.size;
    if (!total) return emote_pack::Damaged;
    show(emote_pack::Unpacking, 0, total);
    if (!folder(target)) return write_error();
    std::vector<uint8_t> bytes;
    for (const auto& entry : archive.entries) {
        if (!entry.name.starts_with(inside) || entry.name.back() == '/') continue;
        if (g_cancel) return emote_pack::Stopped;
        const std::string name = entry.name.substr(inside.size());
        if (!safe(name) || !archive.read(entry, bytes)) return emote_pack::Damaged;
        std::wstring out = target + L"\\";
        for (const char c : name) {
            if (c == '/' && !folder(out)) return write_error();
            out += c == '/' ? L'\\' : static_cast<wchar_t>(c);
        }
        File file(out, GENERIC_WRITE, CREATE_ALWAYS);
        if (!file || (!bytes.empty() && !file.write(bytes.data(), static_cast<DWORD>(bytes.size())))) return write_error();
        g_done += entry.size;
    }
    return emote_pack::Finished;
}

// The finished folder appears in one step. What was there without any dances in it is kept under another name.
Status put_in_place(const std::wstring& fresh, const std::wstring& target) {
    if (GetFileAttributesW(target.c_str()) != INVALID_FILE_ATTRIBUTES && !RemoveDirectoryW(target.c_str())) { // removes an empty one only
        bool moved = false;
        for (int i = 1; i < 10 && !moved; ++i) moved = MoveFileExW(target.c_str(), (target + L".old" + std::to_wstring(i)).c_str(), 0);
        if (!moved) return write_error();
    }
    for (int tries = 0; tries < 20; ++tries) { // a virus scanner may still be reading the new files
        if (MoveFileExW(fresh.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) return emote_pack::Finished;
        Sleep(250);
    }
    return write_error();
}

Status run(const Source& source, const std::wstring& mods) {
    const std::wstring part = mods + L"\\" + source.part, fresh = mods + L"\\VIEmotes.new", target = mods + L"\\VIEmotes";
    const uint64_t have = already_here(source, mods);
    ULARGE_INTEGER space{};
    if (GetDiskFreeSpaceExW(mods.c_str(), &space, nullptr, nullptr) && space.QuadPart < source.size - have + source.unpacked)
        return emote_pack::NoSpace;
    Status result = emote_pack::Damaged;
    for (int round = 0; round < 2 && result == emote_pack::Damaged; ++round) { // a bad file is fetched once more
        result = download(source, part);
        if (result == emote_pack::Finished) result = check(source, part);
        if (result == emote_pack::Damaged) DeleteFileW(part.c_str());
    }
    if (result == emote_pack::Finished) result = unpack(source, part, fresh);
    if (result == emote_pack::Finished) result = put_in_place(fresh, target);
    if (result == emote_pack::Finished) DeleteFileW(part.c_str());
    return result;
}

DWORD WINAPI thread_main(void* data) {
    std::unique_ptr<Task> task(static_cast<Task*>(data));
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    Status result = emote_pack::Failed;
    try {
        result = run(task->source, task->mods);
    } catch (...) {} // out of memory
    const HMODULE self = task->self;
    task.reset();
    g_status = result;
    FreeLibraryAndExitThread(self, 0); // the code stays loaded until here
}

} // namespace

void start(const Source& source, const std::wstring& mods) {
    int before = g_status;
    if (emote_pack::running(before) || !g_status.compare_exchange_strong(before, emote_pack::Downloading)) return;
    g_cancel = false;
    show(emote_pack::Downloading, already_here(source, mods), source.size);
    auto task = std::make_unique<Task>(Task{source, mods, nullptr});
    HANDLE thread = nullptr;
    if (GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, reinterpret_cast<LPCWSTR>(&thread_main), &task->self)) {
        const HMODULE self = task->self;
        thread = CreateThread(nullptr, 0, thread_main, task.get(), 0, nullptr);
        if (thread) (void)task.release();
        else FreeLibrary(self);
    }
    if (thread) CloseHandle(thread);
    else g_status = emote_pack::Failed;
}

void cancel() { g_cancel = true; }

Progress progress() { return {static_cast<Status>(g_status.load()), g_done, g_total}; }

uint64_t already_here(const Source& source, const std::wstring& mods) {
    WIN32_FILE_ATTRIBUTE_DATA found{};
    if (!GetFileAttributesExW((mods + L"\\" + source.part).c_str(), GetFileExInfoStandard, &found)) return 0;
    const uint64_t size = static_cast<uint64_t>(found.nFileSizeHigh) << 32 | found.nFileSizeLow;
    return size <= source.size ? size : 0;
}

} // namespace pack
