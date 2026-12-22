// Stands in for PlayerVitals.dll in menu_test: the emote wheel and its files, driven by the test.
#include "../cheat-source/src/emote_pack.h"
#include "../cheat-source/src/extras_catalog.h"
#include <cstdint>

extern "C" {
__declspec(dllexport) int stub_status = emote_pack::Idle, stub_missing = 1, stub_world = 0, stub_on = 0;
__declspec(dllexport) int stub_starts = 0, stub_cancels = 0, stub_submits = 0;
__declspec(dllexport) uint64_t stub_done = 0;

__declspec(dllexport) int emotePack(int order, uint64_t* done, uint64_t* total) {
    using namespace emote_pack;
    *done = stub_done;
    *total = 600ull << 20;
    if (order == Look) return stub_missing ? Missing : Idle;
    if (order == Start) { ++stub_starts; stub_status = Downloading; }
    if (order == Cancel) ++stub_cancels;
    return stub_status;
}
__declspec(dllexport) int extraControl(int operation, int id, int option) {
    using namespace extras;
    if (operation == in_world) return stub_world;
    if (operation == tagged_results) return option == 1;
    if (operation == 1) return id == EmoteWheel && stub_on;
    if ((operation == 0 || operation == submit_action) && id == EmoteWheel) { ++stub_submits; return 1; }
    return 0;
}
}
