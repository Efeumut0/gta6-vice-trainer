// Input: ViceHook's own view of the keyboard and pads, and keeping them from
// the game while a plugin asks (blockGameInput).
//
// VIctory feeds the game's pad from GetAsyncKeyState (keyboard bindings) and
// XInputGetState (Xbox pads), both called in this process. While blocked,
// those answer "nothing pressed" (all keys; the pad's d-pad, A and B) to every
// caller but ViceHook, which calls the originals.
#define VICEHOOK_BUILDING
#include <windows.h>
#include <xinput.h>

#include <atomic>
#include <cmath>
#include <cstddef>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <share.h>

#include "MinHook.h"
#include "core.h"
#include "../sdk/inc/main.h"

namespace {

using KeyFn = SHORT(WINAPI*)(int);
using PadFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
KeyFn g_key = GetAsyncKeyState;  // the original once hooked
PadFn g_pad;                     // the original XInputGetState, or null without XInput

std::atomic<uint32_t> g_block;
std::atomic<ULONGLONG> g_blockAt;
uint32_t g_blockNext;  // asked during the current tick

constexpr WORD kPadNav = XINPUT_GAMEPAD_DPAD_UP | XINPUT_GAMEPAD_DPAD_DOWN | XINPUT_GAMEPAD_DPAD_LEFT |
                         XINPUT_GAMEPAD_DPAD_RIGHT | XINPUT_GAMEPAD_A | XINPUT_GAMEPAD_B;

// LARP reads the mouse with GetRawInputData and turns it into the game's look stick. A script that holds the
// camera (a wardrobe, a shop, a cutscene, a mission scene) blocks that stick, not the motion itself, which
// is counted here for the free camera. Each input is counted once, however often it is read.
using RawFn = UINT(WINAPI*)(HRAWINPUT, UINT, LPVOID, PUINT, UINT);
RawFn g_raw;
std::atomic<long long> g_mouseX, g_mouseY;
std::atomic<int> g_wheel;  // WHEEL_DELTA (120) a notch, up positive
std::atomic<long> g_watchX, g_watchY, g_watchWheel;  // the same once more, for the emote wheel
std::atomic<HRAWINPUT> g_lastRaw{nullptr};

UINT WINAPI hkRaw(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT header) {
    const UINT r = g_raw(input, command, data, size, header);
    if (command == RID_INPUT && data && r != UINT(-1) && r >= offsetof(RAWINPUT, data) + sizeof(RAWMOUSE)) {
        const auto* raw = static_cast<const RAWINPUT*>(data);
        if (raw->header.dwType == RIM_TYPEMOUSE && g_lastRaw.exchange(input) != input) {
            if (!(raw->data.mouse.usFlags & MOUSE_MOVE_ABSOLUTE)) {
                g_mouseX += raw->data.mouse.lLastX;
                g_mouseY += raw->data.mouse.lLastY;
                g_watchX += raw->data.mouse.lLastX;
                g_watchY += raw->data.mouse.lLastY;
            }
            if (raw->data.mouse.usButtonFlags & RI_MOUSE_WHEEL) {
                g_wheel += static_cast<SHORT>(raw->data.mouse.usButtonData);
                g_watchWheel += static_cast<SHORT>(raw->data.mouse.usButtonData);
            }
        }
    }
    return r;
}

bool blocked(uint32_t what) {
    // A block lapses when ticks stop (pause menu, loading): never strand the player.
    return (g_block.load(std::memory_order_relaxed) & what) && GetTickCount64() - g_blockAt.load() < 500;
}

SHORT WINAPI hkKey(int vk) { return blocked(VH_BLOCK_KEYBOARD) ? 0 : g_key(vk); }

DWORD WINAPI hkPad(DWORD slot, XINPUT_STATE* state) {
    DWORD r = g_pad(slot, state);
    if (r == ERROR_SUCCESS && state && blocked(VH_BLOCK_PAD_NAV)) state->Gamepad.wButtons &= ~kPadNav;
    return r;
}

template <typename F>
bool hook(void* target, void* detour, F* original) {
    if (!target) return false;
    void* tramp = nullptr;
    if (MH_CreateHook(target, detour, &tramp) != MH_OK) return false;
    if (MH_EnableHook(target) != MH_OK) { MH_RemoveHook(target); return false; }
    *original = reinterpret_cast<F>(tramp);
    return true;
}

// Polling an empty XInput slot is slow (about a millisecond), so empty slots
// are only looked at again every two seconds.
XINPUT_STATE g_padState[XUSER_MAX_COUNT];
bool g_padOn[XUSER_MAX_COUNT];
ULONGLONG g_padRetry[XUSER_MAX_COUNT];
ULONGLONG g_padPolled;

void pollPads() {
    ULONGLONG now = GetTickCount64();
    if (!g_pad || now == g_padPolled) return;
    g_padPolled = now;
    for (DWORD i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!g_padOn[i] && now < g_padRetry[i]) continue;
        g_padOn[i] = g_pad(i, &g_padState[i]) == ERROR_SUCCESS;
        if (!g_padOn[i]) g_padRetry[i] = now + 2000;
    }
}

}  // namespace

// PlayerVitals (inside another mod loader): the game's keyboard and pads are left alone, only the mouse's
// motion is counted, and pads are read through XInput's own function.
void inputStartMouse() {
    void* raw = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetRawInputData"));
    if (!hook(raw, reinterpret_cast<void*>(&hkRaw), &g_raw))
        vhLog("input: GetRawInputData not hooked, the free camera turns with the game's look control only");
    HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
    if (!x) x = LoadLibraryW(L"xinput1_4.dll");
    g_pad = x ? reinterpret_cast<PadFn>(GetProcAddress(x, "XInputGetState")) : nullptr;
}

void inputStart() {
    if (!hook(reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetAsyncKeyState")),
              reinterpret_cast<void*>(&hkKey), &g_key))
        vhLog("input: GetAsyncKeyState not hooked, blockGameInput cannot block the keyboard");
    HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
    if (!x) x = LoadLibraryW(L"xinput1_4.dll");
    void* raw = reinterpret_cast<void*>(GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetRawInputData"));
    if (!hook(raw, reinterpret_cast<void*>(&hkRaw), &g_raw))
        vhLog("input: GetRawInputData not hooked, the free camera turns with the game's look control only");
    void* get = x ? reinterpret_cast<void*>(GetProcAddress(x, "XInputGetState")) : nullptr;
    if (!hook(get, reinterpret_cast<void*>(&hkPad), &g_pad)) {
        g_pad = reinterpret_cast<PadFn>(get);
        vhLog("input: XInputGetState %s", get ? "not hooked, pads cannot be blocked" : "missing, no pad input");
    }
}

bool keyDownRaw(int vk) { return g_key(vk) < 0; }

WORD padButtonsRaw() {
    pollPads();
    WORD b = 0;
    for (int i = 0; i < XUSER_MAX_COUNT; i++)
        if (g_padOn[i]) b |= g_padState[i].Gamepad.wButtons;
    return b;
}

uint8_t padTriggersRaw() {
    pollPads();
    uint8_t t = 0;
    for (int i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!g_padOn[i]) continue;
        if (g_padState[i].Gamepad.bLeftTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 1;
        if (g_padState[i].Gamepad.bRightTrigger > XINPUT_GAMEPAD_TRIGGER_THRESHOLD) t |= 2;
    }
    return t;
}

bool padSticksRaw(float sticks[4]) {
    pollPads();
    bool any = false;
    for (int k = 0; k < 4; k++) sticks[k] = 0.f;
    const auto axis = [](SHORT v, int dead) {
        const int m = std::abs(static_cast<int>(v));
        if (m <= dead) return 0.f;
        return static_cast<float>(m - dead) / static_cast<float>(32767 - dead) * (v < 0 ? -1.f : 1.f);
    };
    for (int i = 0; i < XUSER_MAX_COUNT; i++) {
        if (!g_padOn[i]) continue;
        any = true;
        const auto& pad = g_padState[i].Gamepad;
        sticks[0] += axis(pad.sThumbLX, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
        sticks[1] += axis(pad.sThumbLY, XINPUT_GAMEPAD_LEFT_THUMB_DEADZONE);
        sticks[2] += axis(pad.sThumbRX, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
        sticks[3] += axis(pad.sThumbRY, XINPUT_GAMEPAD_RIGHT_THUMB_DEADZONE);
    }
    for (int k = 0; k < 4; k++) sticks[k] = (std::max)(-1.f, (std::min)(1.f, sticks[k]));
    return any;
}

bool rawMouseTake(long& dx, long& dy) {
    dx = static_cast<long>(g_mouseX.exchange(0));
    dy = static_cast<long>(g_mouseY.exchange(0));
    return dx || dy;
}

int rawWheelTake() { return g_wheel.exchange(0); }

void watchMouseTake(long& dx, long& dy, int& wheel) {
    dx = g_watchX.exchange(0);
    dy = g_watchY.exchange(0);
    wheel = static_cast<int>(g_watchWheel.exchange(0));
}

void larpMouseSettings(float& sensitivity, bool& invertY) {
    sensitivity = 1.f;
    invertY = false;
    FILE* file = _wfsopen((vhDir() + L"\\..\\controls.ini").c_str(), L"r", _SH_DENYNO);
    if (!file) return;
    char line[256];
    while (std::fgets(line, sizeof line, file)) {
        char key[64] = {};
        char value[64] = {};
        if (sscanf_s(line, " %63[a-z_] = %63s", key, unsigned(sizeof key), value, unsigned(sizeof value)) != 2) continue;
        if (!std::strcmp(key, "sensitivity")) {
            const float s = static_cast<float>(std::atof(value));
            if (std::isfinite(s) && s >= 0.05f && s <= 10.f) sensitivity = s;
        } else if (!std::strcmp(key, "invert_y")) {
            invertY = std::atoi(value) != 0;
        }
    }
    std::fclose(file);
}

void inputEndFrame() {
    g_block = g_blockNext;
    g_blockAt = GetTickCount64();
    g_blockNext = 0;
}

VH_API void blockGameInput(uint32_t what) { g_blockNext |= what; }
