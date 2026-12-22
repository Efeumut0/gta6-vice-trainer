// Stands in for the emote wheel (vice-reference/emotes/host.cpp): notes what the rows asked of it.
#pragma once
#include "../vice-reference/emotes/host.h"
#include "../cheat-source/src/emote_pack.h"
#include <string>
namespace emote_stub {
inline emotes::State now = emotes::State::Off, missing = emotes::State::Off;
inline emotes::Frame frame;
inline int metres = -1;
inline float volume = -1.f;
inline bool dancing = false;
inline std::string words;
inline int order = -1;
}
namespace emotes {
void want(bool on) { emote_stub::now = on ? State::Loading : State::Off; }
State state() { return emote_stub::now; }
State check() { return emote_stub::missing; }
void frame(const Frame& now) { emote_stub::frame = now; }
void party(int metres) { emote_stub::metres = metres; }
void music(float volume) { emote_stub::volume = volume; }
bool stop_dancing() { const bool was = emote_stub::dancing; emote_stub::dancing = false; return was; }
void text(int, const char* utf8) { emote_stub::words = utf8; }
int pack(int order, uint64_t& done, uint64_t& total) { emote_stub::order = order; done = 1; total = 2; return emote_pack::Downloading; }
}
