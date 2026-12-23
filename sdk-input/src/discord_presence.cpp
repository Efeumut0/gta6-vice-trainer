// Shows the game's own Discord application (Grand Theft Auto VI) with "Modded" as the details
// line, linked to the trainer's repository, and a button to our Discord server, while the "Discord durumu" setting is on. Talks to the local Discord client over its IPC
// pipe; nothing goes to the network from here. When Discord is not running it retries quietly.
#include "discord_presence.h"

#include "host.h"

#include <Windows.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <string>
#include <string_view>
#include <thread>

namespace discord_presence {
namespace {

using steady = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr const char* client_id = "1445160676522856458"; // Grand Theft Auto VI
constexpr const char* large_image =
    "https://cdn.discordapp.com/app-icons/1445160676522856458/251322eb2a778edc62ecce8d791e3701.png?size=512";
// This invite gives the "From Status" role, which tells who came from here.
constexpr const char* server_invite = "https://discord.gg/ECBTDU4kgv";
constexpr uint32_t max_frame = 64 * 1024;

enum : uint32_t { OpHandshake = 0, OpFrame = 1, OpClose = 2, OpPing = 3, OpPong = 4 };

std::atomic_bool started = false;
std::atomic_bool stop_requested = false;

void log(victory_mod_log_level level, std::string_view text) {
    host::log(level, ("Discord presence: " + std::string(text)).c_str());
}

class Pipe {
public:
    Pipe() = default;
    Pipe(const Pipe&) = delete;
    Pipe& operator=(const Pipe&) = delete;
    ~Pipe() { close(); }

    bool connected() const { return handle_ != INVALID_HANDLE_VALUE; }

    void close() {
        if (connected()) {
            CloseHandle(handle_);
            handle_ = INVALID_HANDLE_VALUE;
        }
    }

    bool open() {
        for (int index = 0; index < 10; ++index) {
            wchar_t name[40];
            swprintf_s(name, L"\\\\.\\pipe\\discord-ipc-%d", index);
            handle_ = CreateFileW(name, GENERIC_READ | GENERIC_WRITE, 0, nullptr, OPEN_EXISTING, 0, nullptr);
            if (connected()) return true;
        }
        return false;
    }

    // False once Discord has closed its end.
    bool available(DWORD& bytes) const {
        bytes = 0;
        return PeekNamedPipe(handle_, nullptr, 0, nullptr, &bytes, nullptr) != 0;
    }

    bool write(uint32_t op, std::string_view json) {
        std::string frame(8 + json.size(), '\0');
        const uint32_t header[2] = {op, static_cast<uint32_t>(json.size())};
        std::memcpy(frame.data(), header, sizeof(header));
        std::memcpy(frame.data() + 8, json.data(), json.size());
        DWORD written = 0;
        return WriteFile(handle_, frame.data(), static_cast<DWORD>(frame.size()), &written, nullptr) &&
               written == frame.size();
    }

    // One whole frame, waiting at most `timeout` for it to start.
    bool read(uint32_t& op, std::string& json, std::chrono::milliseconds timeout) {
        const auto deadline = steady::now() + timeout;
        DWORD bytes = 0;
        for (;;) {
            if (!available(bytes)) return false;
            if (bytes >= 8) break;
            if (steady::now() >= deadline || stop_requested) return false;
            std::this_thread::sleep_for(20ms);
        }
        uint32_t header[2]{};
        if (!read_exact(header, sizeof(header)) || header[1] > max_frame) return false;
        op = header[0];
        json.assign(header[1], '\0');
        return read_exact(json.data(), header[1]);
    }

private:
    bool read_exact(void* output, DWORD size) {
        auto* cursor = static_cast<char*>(output);
        while (size) {
            DWORD read = 0;
            if (!ReadFile(handle_, cursor, size, &read, nullptr) || !read) return false;
            cursor += read;
            size -= read;
        }
        return true;
    }

    HANDLE handle_ = INVALID_HANDLE_VALUE;
};

bool contains(std::string_view text, std::string_view fragment) {
    return text.find(fragment) != std::string_view::npos;
}

bool handshake(Pipe& pipe) {
    char payload[96];
    std::snprintf(payload, sizeof(payload), R"({"v":1,"client_id":"%s"})", client_id);
    uint32_t op = 0;
    std::string reply;
    if (!pipe.write(OpHandshake, payload) || !pipe.read(op, reply, 5s)) return false;
    if (op == OpFrame && contains(reply, R"("evt":"READY")")) return true;
    log(VICTORY_MOD_LOG_WARNING, "Discord refused the connection: " + reply.substr(0, 300));
    return false;
}

// Answers pings and notices a close; false when the connection is gone.
bool service(Pipe& pipe) {
    DWORD bytes = 0;
    while (pipe.available(bytes)) {
        if (bytes < 8) return true;
        uint32_t op = 0;
        std::string message;
        if (!pipe.read(op, message, 0ms)) return false;
        if (op == OpClose) return false;
        if (op == OpPing && !pipe.write(OpPong, message)) return false;
    }
    return false;
}

// show=false clears the activity. False only when the pipe failed.
bool set_activity(Pipe& pipe, bool show, unsigned nonce, bool quiet = false) {
    char payload[768];
    if (show) {
        std::snprintf(payload, sizeof(payload),
            R"({"cmd":"SET_ACTIVITY","args":{"pid":%lu,"activity":{"details":"Modded","details_url":"https://github.com/Efeumut0/gta6-vice-trainer","assets":{"large_image":"%s"},"buttons":[{"label":"Vice Trainer Discord Server","url":"%s"}]}},"nonce":"%u"})",
            GetCurrentProcessId(), large_image, server_invite, nonce);
    } else {
        std::snprintf(payload, sizeof(payload),
            R"({"cmd":"SET_ACTIVITY","args":{"pid":%lu,"activity":null},"nonce":"%u"})",
            GetCurrentProcessId(), nonce);
    }
    if (!pipe.write(OpFrame, payload)) return false;
    char wanted_nonce[32];
    std::snprintf(wanted_nonce, sizeof(wanted_nonce), R"("nonce":"%u")", nonce);
    const auto deadline = steady::now() + 5s;
    while (steady::now() < deadline && !stop_requested) {
        uint32_t op = 0;
        std::string reply;
        if (!pipe.read(op, reply, 5s)) return false;
        if (op == OpClose) return false;
        if (op == OpPing) {
            if (!pipe.write(OpPong, reply)) return false;
            continue;
        }
        if (!contains(reply, wanted_nonce)) continue;
        if (contains(reply, R"("evt":"ERROR")")) log(VICTORY_MOD_LOG_WARNING, "SET_ACTIVITY failed: " + reply.substr(0, 300));
        else if (!quiet) log(VICTORY_MOD_LOG_INFO, show ? "activity shown" : "activity cleared");
        return true;
    }
    return true; // no answer in time; the request was still delivered
}

void run() {
    Pipe pipe;
    bool shown = false;
    unsigned nonce = 0;
    // Sent again now and then: with another app (Medal, for one) also setting an activity, Discord
    // shows only one of them, and a fresh update may be what it picks.
    auto last_sent = steady::time_point{};
    auto next_attempt = steady::time_point{};
    bool reported_missing = false;
    while (!stop_requested) {
        const bool wanted = menu::discord_presence_enabled();
        if (pipe.connected() && !service(pipe)) {
            pipe.close();
            shown = false;
            log(VICTORY_MOD_LOG_INFO, "Discord closed the connection");
        }
        if (wanted && !pipe.connected() && steady::now() >= next_attempt) {
            next_attempt = steady::now() + 15s;
            if (!pipe.open()) {
                if (!reported_missing) log(VICTORY_MOD_LOG_INFO, "Discord is not running; retrying every 15 s");
                reported_missing = true;
            } else if (!handshake(pipe)) {
                pipe.close();
            } else {
                reported_missing = false;
                log(VICTORY_MOD_LOG_INFO, "connected");
            }
        }
        if (pipe.connected()) {
            if (wanted && !shown) {
                if (set_activity(pipe, true, ++nonce)) {
                    shown = true;
                    last_sent = steady::now();
                } else {
                    pipe.close();
                }
            } else if (wanted && steady::now() - last_sent >= 60s) {
                if (set_activity(pipe, true, ++nonce, true)) last_sent = steady::now();
                else { pipe.close(); shown = false; }
            } else if (!wanted) {
                if (shown) set_activity(pipe, false, ++nonce);
                pipe.close();
                shown = false;
            }
        }
        std::this_thread::sleep_for(500ms);
    }
}

} // namespace

void start() {
    if (started.exchange(true)) return;
    std::thread(run).detach();
}

void stop() {
    stop_requested = true;
}

} // namespace discord_presence
