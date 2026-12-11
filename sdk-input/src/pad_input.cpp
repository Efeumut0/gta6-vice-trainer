// Pad buttons for the trainer's shortcuts.
//
// Adapted from ViceHook's src/input.cpp (MIT, Copyright (c) Ethan Aldrich; see licenses/ViceHook.txt).
// GetAsyncKeyState never reports pads, so they are read here: XInput pads directly, and the pads LARP
// reads through SDL 3 (PlayStation pads included) from LARP's own SDL_GetGamepadButton / SDL_GetGamepadAxis
// calls. No SDL function is ever called from here: SDL holds its joystick lock during those calls and
// waiting on it from another thread can stall the game.
#include "pad_input.h"

#include <Windows.h>
#include <Xinput.h>

#include <atomic>
#include <cstdlib>

#include "MinHook.h"

namespace pad_input {
namespace {

constexpr uint32_t left_trigger = 0x10000, right_trigger = 0x20000;

using PadFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
PadFn xinput_get;
bool xinput_looked;

enum : int { kSdlSouth, kSdlEast, kSdlWest, kSdlNorth, kSdlBack, kSdlGuide, kSdlStart, kSdlLeftStick,
             kSdlRightStick, kSdlLeftShoulder, kSdlRightShoulder, kSdlUp, kSdlDown, kSdlLeft, kSdlRight };
enum : int { kSdlLeftTrigger = 4, kSdlRightTrigger = 5, kSdlAxes = 6 };
const struct { int sdl; WORD bit; } kSdlButtons[] = {
    {kSdlSouth, XINPUT_GAMEPAD_A},       {kSdlEast, XINPUT_GAMEPAD_B},
    {kSdlWest, XINPUT_GAMEPAD_X},        {kSdlNorth, XINPUT_GAMEPAD_Y},
    {kSdlBack, XINPUT_GAMEPAD_BACK},     {kSdlStart, XINPUT_GAMEPAD_START},
    {kSdlLeftStick, XINPUT_GAMEPAD_LEFT_THUMB}, {kSdlRightStick, XINPUT_GAMEPAD_RIGHT_THUMB},
    {kSdlLeftShoulder, XINPUT_GAMEPAD_LEFT_SHOULDER}, {kSdlRightShoulder, XINPUT_GAMEPAD_RIGHT_SHOULDER},
    {kSdlUp, XINPUT_GAMEPAD_DPAD_UP},    {kSdlDown, XINPUT_GAMEPAD_DPAD_DOWN},
    {kSdlLeft, XINPUT_GAMEPAD_DPAD_LEFT}, {kSdlRight, XINPUT_GAMEPAD_DPAD_RIGHT},
};

using SdlButtonFn = bool(__cdecl*)(void*, int);
using SdlAxisFn = int16_t(__cdecl*)(void*, int);
SdlButtonFn sdl_button;  // trampolines, called only from the detours (LARP's threads)
SdlAxisFn sdl_axis;
HMODULE sdl_module;
void* sdl_target[2];
ULONGLONG sdl_look;

// What LARP last read from each pad. Written by LARP's threads, read by ours: atomics only, no lock.
constexpr int kSdlMax = 8;
constexpr ULONGLONG kSdlStaleMs = 1000;
constexpr ULONGLONG kSdlReuseMs = 5000;
struct SdlSeen {
    std::atomic<void*> pad;
    std::atomic<uint32_t> buttons;
    std::atomic<int16_t> axes[kSdlAxes];
    std::atomic<ULONGLONG> at;
};
SdlSeen sdl_seen[kSdlMax];

SdlSeen* sdl_slot(void* pad, ULONGLONG now) {
    if (!pad) return nullptr;
    for (auto& s : sdl_seen)
        if (s.pad.load(std::memory_order_relaxed) == pad) return &s;
    for (auto& s : sdl_seen) {
        void* old = s.pad.load(std::memory_order_relaxed);
        const ULONGLONG at = s.at.load(std::memory_order_relaxed);
        if (old && (at >= now || now - at < kSdlReuseMs)) continue;
        if (!s.pad.compare_exchange_strong(old, pad)) continue;
        s.buttons.store(0, std::memory_order_relaxed);
        for (auto& a : s.axes) a.store(0, std::memory_order_relaxed);
        return &s;
    }
    return nullptr;
}

bool __cdecl sdl_button_detour(void* pad, int b) {
    const bool down = sdl_button(pad, b);
    if (b >= 0 && b < 32) {
        const ULONGLONG now = GetTickCount64();
        if (SdlSeen* s = sdl_slot(pad, now)) {
            if (down) s->buttons.fetch_or(1u << b, std::memory_order_relaxed);
            else s->buttons.fetch_and(~(1u << b), std::memory_order_relaxed);
            s->at.store(now, std::memory_order_relaxed);
        }
    }
    return down;
}

int16_t __cdecl sdl_axis_detour(void* pad, int a) {
    const int16_t v = sdl_axis(pad, a);
    if (a >= 0 && a < kSdlAxes) {
        const ULONGLONG now = GetTickCount64();
        if (SdlSeen* s = sdl_slot(pad, now)) {
            s->axes[a].store(v, std::memory_order_relaxed);
            s->at.store(now, std::memory_order_relaxed);
        }
    }
    return v;
}

// The trampoline is stored before the hook goes live: LARP polls these functions all the time.
template <typename F>
bool hook(void* target, void* detour, F* original) {
    if (!target) return false;
    void* tramp = nullptr;
    if (MH_CreateHook(target, detour, &tramp) != MH_OK) return false;
    const F before = *original;
    *original = reinterpret_cast<F>(tramp);
    if (MH_EnableHook(target) != MH_OK) {
        *original = before;
        MH_RemoveHook(target);
        return false;
    }
    return true;
}

// SDL3.dll is looked for every 2 s, so a copy LARP loads later is hooked too.
void sdl_find(ULONGLONG now) {
    if (now < sdl_look) return;
    sdl_look = now + 2000;
    const HMODULE m = GetModuleHandleW(L"SDL3.dll");
    if (!m || m == sdl_module) return;
    sdl_module = m;
    void* button = reinterpret_cast<void*>(GetProcAddress(m, "SDL_GetGamepadButton"));
    void* axis = reinterpret_cast<void*>(GetProcAddress(m, "SDL_GetGamepadAxis"));
    for (int i = 0; i < 2; ++i)
        if (sdl_target[i] && sdl_target[i] == (i ? axis : button)) MH_RemoveHook(sdl_target[i]);
    sdl_target[0] = sdl_target[1] = nullptr;
    if (!hook(button, reinterpret_cast<void*>(&sdl_button_detour), &sdl_button)) return;
    sdl_target[0] = button;
    if (axis && hook(axis, reinterpret_cast<void*>(&sdl_axis_detour), &sdl_axis)) sdl_target[1] = axis;
}

uint32_t triggers(BYTE left, BYTE right) {
    return (left > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? left_trigger : 0) |
        (right > XINPUT_GAMEPAD_TRIGGER_THRESHOLD ? right_trigger : 0);
}

XINPUT_STATE pad_state[XUSER_MAX_COUNT];
bool pad_on[XUSER_MAX_COUNT];
ULONGLONG pad_retry[XUSER_MAX_COUNT];

} // namespace

const Key keys[16] = {
    {XINPUT_GAMEPAD_A, 0xC3}, {XINPUT_GAMEPAD_B, 0xC4}, {XINPUT_GAMEPAD_X, 0xC5}, {XINPUT_GAMEPAD_Y, 0xC6},
    {XINPUT_GAMEPAD_RIGHT_SHOULDER, 0xC7}, {XINPUT_GAMEPAD_LEFT_SHOULDER, 0xC8},
    {left_trigger, 0xC9}, {right_trigger, 0xCA},
    {XINPUT_GAMEPAD_DPAD_UP, 0xCB}, {XINPUT_GAMEPAD_DPAD_DOWN, 0xCC},
    {XINPUT_GAMEPAD_DPAD_LEFT, 0xCD}, {XINPUT_GAMEPAD_DPAD_RIGHT, 0xCE},
    {XINPUT_GAMEPAD_START, 0xCF}, {XINPUT_GAMEPAD_BACK, 0xD0},
    {XINPUT_GAMEPAD_LEFT_THUMB, 0xD1}, {XINPUT_GAMEPAD_RIGHT_THUMB, 0xD2},
};

uint32_t buttons() {
    const ULONGLONG now = GetTickCount64();
    uint32_t merged = 0;
    if (!xinput_looked) {
        xinput_looked = true;
        HMODULE x = GetModuleHandleW(L"xinput1_4.dll");
        if (!x) x = LoadLibraryW(L"xinput1_4.dll");
        if (x) xinput_get = reinterpret_cast<PadFn>(GetProcAddress(x, "XInputGetState"));
    }
    // An empty XInput slot is slow to ask (about a millisecond): asked again only every 2 s.
    if (xinput_get)
        for (DWORD i = 0; i < XUSER_MAX_COUNT; ++i) {
            if (!pad_on[i] && now < pad_retry[i]) continue;
            pad_on[i] = xinput_get(i, &pad_state[i]) == ERROR_SUCCESS;
            if (!pad_on[i]) { pad_retry[i] = now + 2000; continue; }
            const auto& g = pad_state[i].Gamepad;
            merged |= g.wButtons | triggers(g.bLeftTrigger, g.bRightTrigger);
        }
    sdl_find(now);
    for (auto& s : sdl_seen) {
        const ULONGLONG at = s.at.load(std::memory_order_relaxed);
        if (!s.pad.load(std::memory_order_relaxed) || (at < now && now - at >= kSdlStaleMs)) continue;
        const uint32_t bits = s.buttons.load(std::memory_order_relaxed);
        for (auto& b : kSdlButtons)
            if (bits & (1u << b.sdl)) merged |= b.bit;
        const auto trigger = [&](int axis) {
            const int16_t v = s.axes[axis].load(std::memory_order_relaxed);
            return static_cast<BYTE>(v <= 0 ? 0 : v >> 7);
        };
        merged |= triggers(trigger(kSdlLeftTrigger), trigger(kSdlRightTrigger));
    }
    return merged;
}

} // namespace pad_input
