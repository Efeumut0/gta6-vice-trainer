// The emote wheel's download against a small web server of its own: cut connections, wrong and damaged files, no
// space, stopping and carrying on.
#include <winsock2.h>
#include <windows.h>
#include <bcrypt.h>
#include "../vice-reference/emotes/pack.h"
#include "../vice-reference/emotes/unzip.h"
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <random>
#include <source_location>
#include <thread>
#pragma comment(lib, "ws2_32.lib")
#pragma comment(lib, "bcrypt.lib")

namespace fs = std::filesystem;
using namespace emote_pack;

// zlib's work: 120 lines of text with codes of its own, and a short line with the fixed ones.
const unsigned char dynamic_text[] = {
    109, 213, 59, 138, 29, 48, 16, 5, 209, 92, 171, 120, 11, 112, 160, 254, 119, 47, 103, 176, 7, 103, 198, 224, 253, 131, 99, 169,
    148, 222, 72, 205, 65, 212, 254, 252, 250, 250, 243, 243, 251, 223, 143, 207, 223, 175, 223, 223, 159, 189, 70, 230, 156, 100, 181, 245,
    57, 233, 170, 168, 115, 178, 149, 149, 231, 228, 43, 38, 206, 41, 86, 136, 159, 83, 46, 55, 59, 167, 90, 22, 122, 78, 189, 180,
    228, 156, 102, 201, 236, 235, 169, 123, 201, 190, 159, 47, 75, 175, 231, 139, 174, 241, 235, 253, 98, 171, 243, 58, 64, 124, 85, 95,
    23, 72, 172, 218, 215, 9, 146, 43, 245, 186, 65, 106, 133, 95, 71, 72, 47, 207, 235, 10, 153, 101, 189, 111, 4, 29, 32, 168,
    0, 65, 12, 8, 1, 131, 41, 24, 244, 192, 160, 5, 6, 101, 48, 200, 128, 65, 20, 13, 188, 105, 224, 155, 8, 166, 68, 80,
    39, 130, 36, 17, 154, 6, 20, 24, 165, 64, 59, 5, 42, 33, 144, 5, 129, 24, 8, 132, 64, 192, 13, 4, 22, 32, 208, 2,
    129, 12, 8, 68, 64, 96, 16, 152, 160, 64, 39, 5, 170, 41, 80, 155, 2, 169, 20, 8, 167, 128, 231, 131, 160, 137, 96, 155,
    8, 170, 68, 16, 7, 66, 192, 96, 10, 6, 61, 48, 104, 129, 65, 25, 12, 50, 96, 16, 5, 3, 31, 24, 184, 0, 193, 140,
    8, 234, 68, 144, 36, 66, 63, 12, 32, 48, 250, 250, 3, 20, 168, 164, 64, 54, 5, 114, 83, 32, 20, 2, 110, 32, 176, 0,
    129, 22, 8, 100, 64, 32, 2, 2, 131, 192, 4, 4, 186, 32, 80, 3, 129, 18, 10, 164, 82, 32, 156, 2, 158, 36, 176, 38,
    130, 109, 34, 168, 18, 65, 252, 129, 64, 131, 105, 26, 204, 134, 65, 179, 200, 197, 34, 39, 139, 28, 44, 178, 179, 200, 206, 34,
    27, 139, 172, 44, 178, 176, 200, 143, 32, 83, 96, 30, 61, 238, 71, 143, 235, 209, 227, 124, 244, 56, 31, 61, 142, 71, 143, 253,
    209, 99, 123, 244, 248, 63,
};
const unsigned char fixed_text[] = {
    75, 203, 75, 195, 128, 10, 229, 25, 169, 169, 57, 0,
};

static int checks = 0;
static void check(bool ok, const char* what, const std::source_location at = std::source_location::current()) {
    if (!ok) {
        std::printf("pack check failed at line %u: %s (status %d)\n", at.line(), what, pack::progress().status);
        std::exit(1);
    }
    ++checks;
}

using Bytes = std::vector<uint8_t>;
struct Item { std::string name; int method; Bytes packed, plain; };
static Bytes zip(const std::vector<Item>& items) {
    Bytes out, list;
    const auto put = [](Bytes& to, uint64_t value, int bytes) { while (bytes--) { to.push_back(static_cast<uint8_t>(value)); value >>= 8; } };
    const auto both = [&](Bytes& to, const Item& item) {
        put(to, 20, 2); put(to, 0, 2); put(to, item.method, 2); put(to, 0, 4);
        put(to, unzip::crc32(item.plain.data(), item.plain.size()), 4);
        put(to, item.packed.size(), 4); put(to, item.plain.size(), 4); put(to, item.name.size(), 2); put(to, 0, 2);
    };
    for (const auto& item : items) {
        const size_t at = out.size();
        put(out, 0x04034B50, 4); both(out, item);
        out.insert(out.end(), item.name.begin(), item.name.end());
        out.insert(out.end(), item.packed.begin(), item.packed.end());
        put(list, 0x02014B50, 4); put(list, 20, 2); both(list, item); put(list, 0, 10); put(list, at, 4);
        list.insert(list.end(), item.name.begin(), item.name.end());
    }
    const size_t at = out.size();
    out.insert(out.end(), list.begin(), list.end());
    put(out, 0x06054B50, 4); put(out, 0, 4); put(out, items.size(), 2); put(out, items.size(), 2);
    put(out, list.size(), 4); put(out, at, 4); put(out, 0, 2);
    return out;
}
static std::string sha256(const Bytes& data) {
    uint8_t digest[32];
    BCryptHash(BCRYPT_SHA256_ALG_HANDLE, nullptr, 0, const_cast<uint8_t*>(data.data()), static_cast<ULONG>(data.size()), digest, 32);
    std::string hex;
    for (const uint8_t byte : digest) { char two[3]; std::snprintf(two, 3, "%02x", byte); hex += two; }
    return hex;
}

// One request a connection. `answer` gets the request's number (from 0) and the byte it asks from.
struct Server {
    struct Answer { int code = 0; size_t send = SIZE_MAX; bool whole = false, flip = false; size_t length = 0; unsigned pause = 0; };
    std::function<Answer(int, size_t)> answer;
    Bytes data;
    std::vector<size_t> asked; // where each request started
    std::mutex lock;
    SOCKET listener = INVALID_SOCKET;
    unsigned short port = 0;
    std::thread thread;

    Server() {
        WSADATA wsa;
        WSAStartup(MAKEWORD(2, 2), &wsa);
        listener = socket(AF_INET, SOCK_STREAM, 0);
        sockaddr_in at{};
        at.sin_family = AF_INET;
        at.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        int size = sizeof(at);
        bind(listener, reinterpret_cast<sockaddr*>(&at), size);
        listen(listener, 8);
        getsockname(listener, reinterpret_cast<sockaddr*>(&at), &size);
        port = ntohs(at.sin_port);
        thread = std::thread([this] {
            for (SOCKET s; (s = accept(listener, nullptr, nullptr)) != INVALID_SOCKET; closesocket(s)) serve(s);
        });
    }
    ~Server() { closesocket(listener); thread.join(); }

    void reset(std::function<Answer(int, size_t)> next) {
        std::lock_guard hold(lock);
        answer = std::move(next);
        asked.clear();
    }
    std::vector<size_t> requests() { std::lock_guard hold(lock); return asked; }

    void serve(SOCKET s) {
        std::string request;
        char buffer[2048];
        while (request.find("\r\n\r\n") == request.npos) {
            const int got = recv(s, buffer, sizeof(buffer), 0);
            if (got <= 0) return;
            request.append(buffer, got);
        }
        const auto say = [&](const std::string& text) { send(s, text.data(), static_cast<int>(text.size()), 0); };
        if (request.starts_with("GET /start")) { say("HTTP/1.1 302 Found\r\nLocation: /real\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return; }
        const size_t range = request.find("Range: bytes=");
        size_t from = range == request.npos ? 0 : std::strtoull(request.c_str() + range + 13, nullptr, 10);
        Answer a;
        {
            std::lock_guard hold(lock);
            asked.push_back(from);
            a = answer(static_cast<int>(asked.size()) - 1, from);
        }
        if (a.code) { say("HTTP/1.1 " + std::to_string(a.code) + " No\r\nContent-Length: 0\r\nConnection: close\r\n\r\n"); return; }
        if (a.length) { say("HTTP/1.1 200 OK\r\nContent-Length: " + std::to_string(a.length) + "\r\nConnection: close\r\n\r\n" + std::string(a.length, 'x')); return; }
        if (a.whole) from = 0;
        std::string head = from ? "HTTP/1.1 206 Partial Content\r\nContent-Range: bytes " + std::to_string(from) + "-" +
            std::to_string(data.size() - 1) + "/" + std::to_string(data.size()) : "HTTP/1.1 200 OK";
        say(head + "\r\nContent-Length: " + std::to_string(data.size() - from) + "\r\nConnection: close\r\n\r\n");
        Bytes copy(data.begin() + from, data.end());
        if (a.flip) copy[copy.size() / 2] ^= 1;
        copy.resize((std::min)(copy.size(), a.send));
        for (size_t at = 0; at < copy.size();) {
            const int sent = send(s, reinterpret_cast<const char*>(copy.data() + at), static_cast<int>((std::min<size_t>)(copy.size() - at, 65536)), 0);
            if (sent <= 0) return;
            at += sent;
            if (a.pause) Sleep(a.pause);
        }
        shutdown(s, SD_SEND);
        while (recv(s, buffer, sizeof(buffer), 0) > 0) {}
    }
};

static Bytes contents(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return {std::istreambuf_iterator<char>(in), {}};
}
static Status finish(const std::function<void(pack::Progress)>& watch = {}) {
    for (const ULONGLONG end = GetTickCount64() + 20000; GetTickCount64() < end; Sleep(1)) {
        const auto now = pack::progress();
        if (!running(now.status)) return now.status;
        if (watch) watch(now);
    }
    check(false, "the download never ended");
    return Idle;
}

int main() {
    std::setvbuf(stdout, nullptr, _IONBF, 0);
    std::mt19937 random(6);
    Bytes music(3500000), text;
    for (auto& byte : music) byte = static_cast<uint8_t>(random());
    for (int i = 0; i < 120; ++i) {
        char line[64];
        std::snprintf(line, sizeof(line), "%d dances, page %d\n", i * 7919 % 1000, i % 20);
        text.insert(text.end(), line, line + std::strlen(line));
    }
    const std::string wheel = "fnfnfnfnfnfnfnfnfnfn wheel";
    const Item clip{"scripts/vi_emotes/poses/a.vian", 8, {std::begin(dynamic_text), std::end(dynamic_text)}, text};
    const Item icon{"scripts/vi_emotes/ui/fn/b.png", 8, {std::begin(fixed_text), std::end(fixed_text)}, {wheel.begin(), wheel.end()}};
    const Item song{"scripts/vi_emotes/rdr/x/loop.wav", 0, music, music};
    const Item plugin{"plugins/vi-emotes-pose.asi", 0, {1, 2, 3}, {1, 2, 3}};

    // A path with letters outside ASCII, as in many Windows user names.
    const fs::path mods = fs::temp_directory_path() / (L"pack ığü мод " + std::to_wstring(GetCurrentProcessId()));
    fs::create_directories(mods);
    const fs::path target = mods / L"VIEmotes", part = mods / L"test.part";
    Server server;
    server.data = zip({plugin, clip, song, icon});
    const auto good = [](int, size_t) { return Server::Answer{}; };
    std::string sum = sha256(server.data);
    pack::Source source{L"127.0.0.1", server.port, false, L"/start", L"test.part", server.data.size(), sum.c_str(), "scripts/vi_emotes/", 4000000, 1};
    const auto go = [&] { pack::start(source, mods); };
    const auto installed = [&] {
        return contents(target / L"poses/a.vian") == text && contents(target / L"rdr/x/loop.wav") == music &&
            contents(target / L"ui/fn/b.png") == icon.plain && !fs::exists(part) && !fs::exists(mods / L"VIEmotes.new") &&
            std::distance(fs::recursive_directory_iterator(target), {}) == 8;
    };

    server.reset(good);
    go(); go(); // the second one changes nothing
    check(finish() == Finished && installed(), "a plain download over a redirect");
    check(server.requests().size() == 1, "one request");
    fs::remove_all(target);
    std::puts("A plain download is checked, unpacked and put in place, without the plugin");

    server.reset([](int i, size_t) { return Server::Answer{.send = i < 2 ? 1200000u : SIZE_MAX}; });
    bool forwards = true;
    uint64_t before = 0;
    go();
    check(finish([&](pack::Progress p) {
        if (p.status != Downloading && p.status != Reconnecting) return;
        forwards &= p.done >= before && p.total == source.size;
        before = p.done;
    }) == Finished && installed(), "two cut connections");
    const auto starts = server.requests();
    check(forwards && starts.size() == 3 && starts[0] == 0 && starts[1] == 1200000 && starts[2] == 2400000, "each request carries on");
    fs::remove_all(target);

    server.reset([](int i, size_t) { return i ? Server::Answer{.code = 503} : Server::Answer{.send = 700000}; });
    go();
    check(finish() == NoNetwork && fs::file_size(part) == 700000 && !fs::exists(target), "no connection keeps the part");
    check(server.requests().size() == 8 && pack::already_here(source, mods) == 700000, "eight tries");
    server.reset(good);
    go();
    check(finish() == Finished && installed() && server.requests() == std::vector<size_t>{700000}, "the next time carries on");
    fs::remove_all(target);

    std::ofstream(part, std::ios::binary) << "old bytes";
    server.reset([](int, size_t) { return Server::Answer{.whole = true}; });
    go();
    check(finish() == Finished && installed(), "a server that sends everything again");
    fs::remove_all(target);
    std::puts("Cut connections, failed tries and a part from last time carry on where they were");

    server.reset([](int i, size_t) { return Server::Answer{.flip = i == 0}; });
    go();
    check(finish() == Finished && installed() && server.requests().size() == 2, "a damaged file is fetched once more");
    fs::remove_all(target);
    server.reset([](int, size_t) { return Server::Answer{.flip = true}; });
    go();
    check(finish() == Damaged && !fs::exists(part) && !fs::exists(target) && !fs::exists(mods / L"VIEmotes.new") && server.requests().size() == 2, "damaged twice");
    server.reset([](int, size_t) { return Server::Answer{.length = 500}; });
    go();
    check(finish() == WrongFile && server.requests().size() == 1, "a sign-in page instead of the file");
    server.reset([](int, size_t) { return Server::Answer{.code = 404}; });
    go();
    check(finish() == WrongFile && server.requests().size() == 1, "no such file");
    std::puts("A damaged or different file never reaches the mods folder");

    server.reset([](int, size_t) { return Server::Answer{.pause = 20}; });
    go();
    check(finish([](pack::Progress p) { if (p.done > 500000) pack::cancel(); }) == Stopped, "stopping");
    check(fs::file_size(part) > 500000 && fs::file_size(part) < source.size && !fs::exists(target), "a stopped download keeps its part");
    fs::create_directories(target / L"poses"); // no dances in it: kept, but out of the way
    std::ofstream(target / L"poses/mine.txt") << "mine";
    server.reset(good);
    go();
    check(finish() == Finished && installed() && server.requests().front() > 500000, "carrying on after stopping");
    check(fs::exists(mods / L"VIEmotes.old1/poses/mine.txt"), "what was there is kept");
    fs::remove_all(target);
    fs::create_directories(target);
    go();
    check(finish() == Finished && installed() && !fs::exists(mods / L"VIEmotes.old2"), "an empty folder is replaced");
    fs::remove_all(target);
    std::puts("Stopping keeps the part, and a folder already there is not lost");

    server.reset(good);
    source.unpacked = 1ull << 60;
    go();
    check(finish() == NoSpace && server.requests().empty() && !fs::exists(part), "no space: nothing is asked for");
    source.unpacked = 4000000;
    pack::start(source, mods / L"nowhere");
    check(finish() == NoWrite, "a folder that cannot be written");
    std::puts("Too little space and a folder that cannot be written are told apart");

    for (const char* name : {"scripts/vi_emotes/../../out.txt", "scripts/vi_emotes/C:out.txt", "scripts/vi_emotes//out.txt", "scripts/vi_emotes/a\\..\\out.txt"}) {
        server.data = zip({{name, 0, {1}, {1}}});
        sum = sha256(server.data);
        source.size = server.data.size();
        source.sha256 = sum.c_str();
        go();
        check(finish() == Damaged && !fs::exists(target) && !fs::exists(mods / L"out.txt"), name);
        fs::remove(part);
    }
    unzip::Archive archive;
    Bytes whole = zip({clip, icon}), out;
    int refused = 0;
    for (int i = 0; i < 20000; ++i) {
        Bytes bad = whole;
        for (int k = 0; k < 1 + i % 3; ++k) bad[random() % bad.size()] = static_cast<uint8_t>(random());
        if (i % 5 == 0) bad.resize(random() % bad.size());
        if (!archive.open(bad.data(), bad.size())) { ++refused; continue; }
        for (const auto& entry : archive.entries) if (!archive.read(entry, out)) ++refused;
    }
    check(refused > 10000, "changed archives are refused");
    std::puts("Archives that lead out of the folder or are damaged are refused");

    fs::remove_all(mods);
    std::printf("%d download checks passed\n", checks);
}
