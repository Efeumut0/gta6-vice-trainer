#pragma once
#include <cstdint>

namespace key_hook {
// Starts a low-level keyboard hook on a thread of its own. Every key press is latched, so a tap
// shorter than one menu frame is still seen; keys are never swallowed. Safe to call more than once.
void start();
void stop();
bool running();
// Down now, or pressed since the last call (the latch is cleared by reading it).
bool down_or_tapped(unsigned vk);
}
