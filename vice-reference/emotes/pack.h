// Fetches the dance files on a thread of its own. Uses nothing of the game, so vitals-check/pack_test.cpp drives it
// against a server of its own.
#pragma once
#include "../../cheat-source/src/emote_pack.h"
#include <cstdint>
#include <string>

namespace pack {

struct Source {
    const wchar_t* host;
    unsigned short port;
    bool secure;
    const wchar_t* path;
    const wchar_t* part;   // the unfinished download's name, in the mods folder; names the version
    uint64_t size;
    const char* sha256;    // lower case hex
    const char* inside;    // the folder of the archive that is taken; the rest is left out
    uint64_t unpacked;     // what that folder takes on the disk
    unsigned retry_ms = 1000;
};

struct Progress { emote_pack::Status status; uint64_t done, total; };

extern const Source release; // VI Emotes 2.0.1

void start(const Source& source, const std::wstring& mods); // into <mods>\VIEmotes; does nothing while one runs
void cancel();                                              // the part already here stays for next time
Progress progress();
uint64_t already_here(const Source& source, const std::wstring& mods);

} // namespace pack
