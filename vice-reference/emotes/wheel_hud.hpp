// The emote wheel: its look and its keys. After VI Emotes' Fortnite-style wheel (its Kerosene add-on,
// https://github.com/skicarver522/VI-Emotes), MIT: see licenses/VIEmotes.txt.
#pragma once

namespace vi_wheel {

void init();     // after vi_rt::init and canvas::start
void shutdown();

bool is_open();
void close();    // without picking anything
// Every frame, before vi_rt::tick. busy: the trainer's menu or a flying camera has the keys.
void tick(double dt, bool busy);

// W, A, S, D, Space and the left stick: they end a dance, or walk in the ones that can.
void get_move_input(bool& forward, bool& other);

} // namespace vi_wheel
