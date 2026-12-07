#include "game.h"

#include <atomic>

namespace game {
namespace {

// Scarlett 1.0.2.1. Signatures and Focus object identity from oakboat/gta6master
// (MIT), analysis/focus-and-weapon-customization-scarlett.md.
constexpr code_signature apply_delta{0x008DC650,
    {0x41,0x56,0x56,0x57,0x53,0x48,0x83,0xEC,0x48,0xC5,0xF8,0x29}};
constexpr code_signature negative_branch{0x008DC6D6,
    {0xFF,0xC8,0x0F,0x98,0xC1,0xC5,0xF8,0x2E,0xF0,0x0F,0x93,0xC2}};
constexpr uintptr_t focus_vtable = 0x062F8CA0;
constexpr uintptr_t focus_callback = 0x05B5AB80;
using ApplyDelta = void (*)(uintptr_t, float, uint32_t);
ApplyDelta original = nullptr;
std::atomic<bool> locked{false};
bool installed = false;

bool matches_build() {
    return signature_matches(apply_delta) && signature_matches(negative_branch);
}

void apply_focus_delta(uintptr_t meter, float delta, uint32_t mode) {
    if (delta < 0.0f && locked.load(std::memory_order_relaxed) && meter >= sizeof(uintptr_t)) {
        uintptr_t vtable = 0, callback = 0;
        if (read(meter - sizeof(uintptr_t), &vtable) && vtable == image_base + focus_vtable &&
            read(meter + 0x18, &callback) && callback == image_base + focus_callback) {
            delta = 0.0f;
        }
    }
    original(meter, delta, mode);
}

} // namespace

int VICTORY_MOD_CALL api_focus_lock_state() {
    if (installed) return locked.load(std::memory_order_relaxed);
    return matches_build() ? 0 : -1;
}

int VICTORY_MOD_CALL api_set_focus_lock(int enabled) {
    if (!enabled) {
        locked = false;
        return 1;
    }
    if (!installed) {
        if (!matches_build() || !hook(apply_delta.rva, reinterpret_cast<void*>(&apply_focus_delta),
                reinterpret_cast<void**>(&original))) {
            return 0;
        }
        installed = true;
    }
    locked = true;
    return 1;
}

} // namespace game
