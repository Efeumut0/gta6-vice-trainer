// Keyboard state for the trainer's shortcuts.
//
// Polling GetAsyncKeyState once a frame misses a tap that is shorter than the frame (the external
// window waits 16 ms between frames, longer while the game stalls), and any other mod that hooks
// GetAsyncKeyState can hide keys from it. A low-level hook sees every key, F keys and Esc included,
// however short the press. The hook only records; it always passes the key on.
#include "key_hook.h"

#include <Windows.h>

#include <atomic>

namespace key_hook {
namespace {

std::atomic<bool> held[256];
std::atomic<bool> tapped[256];
std::atomic<DWORD> thread_id{0};
std::atomic<bool> installed{false};
std::atomic<bool> started{false};

void record(unsigned vk, bool is_down) {
    if (vk >= 256) return;
    held[vk].store(is_down, std::memory_order_relaxed);
    if (is_down) tapped[vk].store(true, std::memory_order_relaxed);
}

// The hook reports left and right modifiers; shortcuts use the generic ones as well.
unsigned generic_of(unsigned vk) {
    switch (vk) {
    case VK_LSHIFT: case VK_RSHIFT: return VK_SHIFT;
    case VK_LCONTROL: case VK_RCONTROL: return VK_CONTROL;
    case VK_LMENU: case VK_RMENU: return VK_MENU;
    default: return 0;
    }
}

LRESULT CALLBACK keyboard(int code, WPARAM message, LPARAM data) {
    if (code == HC_ACTION && data) {
        const auto* key = reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
        const bool is_down = message == WM_KEYDOWN || message == WM_SYSKEYDOWN;
        const bool is_up = message == WM_KEYUP || message == WM_SYSKEYUP;
        if (is_down || is_up) {
            record(key->vkCode, is_down);
            if (const unsigned generic = generic_of(key->vkCode)) {
                const unsigned left = generic == VK_SHIFT ? VK_LSHIFT : generic == VK_CONTROL ? VK_LCONTROL : VK_LMENU;
                const bool any = held[left].load(std::memory_order_relaxed) || held[left + 1].load(std::memory_order_relaxed);
                record(generic, any);
                if (is_down) tapped[generic].store(true, std::memory_order_relaxed);
            }
        }
    }
    return CallNextHookEx(nullptr, code, message, data);
}

DWORD WINAPI run(LPVOID) {
    thread_id = GetCurrentThreadId();
    MSG message;
    PeekMessageW(&message, nullptr, WM_USER, WM_USER, PM_NOREMOVE); // make the message queue
    HMODULE self = nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        reinterpret_cast<LPCWSTR>(&keyboard), &self);
    HHOOK hook = SetWindowsHookExW(WH_KEYBOARD_LL, keyboard, self, 0);
    installed = hook != nullptr;
    // A low-level hook is called through this thread's message loop.
    while (hook && GetMessageW(&message, nullptr, 0, 0) > 0) {
        TranslateMessage(&message);
        DispatchMessageW(&message);
    }
    if (hook) UnhookWindowsHookEx(hook);
    installed = false;
    return 0;
}

} // namespace

void start() {
    if (started.exchange(true)) return;
    if (HANDLE thread = CreateThread(nullptr, 0, run, nullptr, 0, nullptr)) {
        SetThreadPriority(thread, THREAD_PRIORITY_ABOVE_NORMAL);
        CloseHandle(thread);
    } else {
        started = false;
    }
}

void stop() {
    if (const DWORD id = thread_id.load()) PostThreadMessageW(id, WM_QUIT, 0, 0);
}

bool running() { return installed.load(); }

bool down_or_tapped(unsigned vk) {
    if (vk >= 256) return false;
    const bool was_tapped = tapped[vk].exchange(false, std::memory_order_relaxed);
    return was_tapped || held[vk].load(std::memory_order_relaxed);
}

} // namespace key_hook
