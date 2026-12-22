// The emote wheel as the trainer sees it: VI Emotes (skicarver522, MIT) built into PlayerVitals.dll. Nothing is
// loaded, hooked or drawn until it is switched on, and switching it off undoes all of it.
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>

namespace emotes {

enum class State { Off, Loading, On, NoFiles, BadFiles, OtherMod, Failed };

void start(HMODULE self); // registers the script fibers; call once, before the first game tick

void want(bool on); // answers at once; state() tells how it went
State state();
int read_files(const std::wstring& root); // the dances found in a VIEmotes folder (ends with a backslash)
State check();      // NoFiles or OtherMod when it cannot be switched on, else Off

struct Frame {
    bool in_world = false; // playing, no loading screen
    bool busy = false;     // the trainer's menu is open, or a flying camera has the controls
};
void frame(const Frame& now); // every game tick

void party(int metres);     // people this near join every dance; 0: only when asked in the wheel
void music(float volume);   // 0: off, 1: as recorded
bool stop_dancing();        // everyone; false when nobody was dancing
void text(int id, const char* utf8); // any thread
int pack(int order, uint64_t& done, uint64_t& total); // emote_pack::Order -> Status; any thread

} // namespace emotes
