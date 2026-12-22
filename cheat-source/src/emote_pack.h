#pragma once
// The emote wheel's files (animations, pictures, music) are VI Emotes' own release, fetched by PlayerVitals.dll once
// the player has said yes to it: int emotePack(order, &done, &total) answers with a status.
namespace emote_pack {
enum Order { Watch, Look, Start, Cancel };
enum Status {
    Idle,         // Watch: nothing going on. Look: the files are here
    Missing,      // Look only; done and total are bytes, a download cut short counts
    Downloading, Reconnecting, Checking, Unpacking, // under way; done and total are bytes
    // How the last one ended, until the next Start:
    Finished, Stopped, NoNetwork, WrongFile, Damaged, NoSpace, NoWrite, Failed,
};
constexpr bool running(int status) { return status >= Downloading && status <= Unpacking; }
}
