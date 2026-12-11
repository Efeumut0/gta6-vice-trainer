#pragma once
#include <cstdint>

namespace pad_input {
// Every connected pad, merged, as XInput button bits (plus 0x10000 left trigger, 0x20000 right trigger).
// Reads XInput pads directly and the pads LARP reads through SDL 3 from its own reads.
uint32_t buttons();
// The virtual key (VK_GAMEPAD_*) for each pad bit, for the shortcut table.
struct Key { uint32_t bit; unsigned vk; };
extern const Key keys[16];
}
