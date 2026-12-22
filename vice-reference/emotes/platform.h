// What VI Emotes' code needs from the program it runs in, answered by host.cpp.
#pragma once

#include "../../cheat-source/src/emote_texts.h"
#include "../sdk/inc/types.h"

namespace platform {

enum Level { info, warning, error };
void log(int level, const char* line);

const char* text(emote_text::Id id); // in the trainer's language; script fiber only
bool key(int vk);                    // held, with the game's window in front

bool spawn(uint64_t model, Vector3 at, Object& out); // waits some frames: only from a posted job
void remove(Object object);
void holster(Ped ped);                // puts away what the hand holds; draw_again gives it back
void draw_again(Ped ped);
void post(void (*job)(void*), void* data);           // runs on a script fiber of its own

struct Mouse {
    float x = 0, y = 0; // where the hand moved since the wheel opened: right and up positive, 1 = far enough to pick
    int notches = 0;    // wheel turned since the last call, up positive
    bool moved = false; // since the last call
};
void mouse_reset();
Mouse mouse();

} // namespace platform
