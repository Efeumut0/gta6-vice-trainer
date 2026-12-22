#pragma once
#include <windows.h>

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

void vhLog(const char* fmt, ...);

// core.cpp
struct NativeInfo {
    uint64_t id;
    const char* name;
    const char* params;  // one letter per parameter: i int, h hash, f float, b bool, a any, e entity, v vector3
    const char* ret;     // "" none, a parameter letter, or "cN" for N raw cells
    const char* confidence;
};
struct NativeContext {
    uint64_t* args;
    uint64_t* ret;
    int32_t argc;
    int32_t retc;
};
using Handler = void (*)(NativeContext*);
const NativeInfo* nativeInfo(uint64_t id);
const NativeInfo* nativeByName(const std::string& upper);
const NativeInfo* nativeTable(size_t* count);
void* nativeHandler(uint64_t id);  // the bound handler (hooks may sit in front of it), or null
bool nativeHooked(uint64_t id);    // ViceHook's own tick hook is on this native
uint8_t* gameBase();
const std::wstring& vhDir();       // folder of ViceHook.dll
void requestReload();              // plugins reload at the end of this tick
extern thread_local bool t_ours;   // set while ViceHook or a plugin is the caller: the tracer skips those calls
int cellsOf(const char* type);     // cells a parameter or return type takes

// overlay.cpp
void overlayStart();
void overlayBeginFrame();  // script thread, before scripts run
void overlayToasts();      // script thread: adds the notifications still showing to this frame
void overlayEndFrame();    // script thread, after: publishes the frame's draw list

// input.cpp
void inputStart();         // after MH_Initialize
void inputStartMouse();    // after MH_Initialize, PlayerVitals: the mouse's motion and plain pad reads only
bool keyDownRaw(int vk);   // never blocked
WORD padButtonsRaw();      // XINPUT_GAMEPAD_* of every connected pad, never blocked
uint8_t padTriggersRaw();  // bit 0 left, bit 1 right trigger pressed
// Sticks of every connected Xbox pad (XInput), never blocked: left x, left y, right x, right y, each -1..1
// with the dead zone taken out, up and right positive. False when no pad is connected.
bool padSticksRaw(float sticks[4]);
// Mouse motion in counts since the last call, as the game itself reads it (GetRawInputData), so no script
// can hold it back. False when the mouse has not moved.
bool rawMouseTake(long& dx, long& dy);
// Mouse wheel turned since the last call, read the same way: WHEEL_DELTA (120) a notch, up positive.
int rawWheelTake();
// Both once more, counted apart: taking them here leaves the two above alone.
void watchMouseTake(long& dx, long& dy, int& wheel);
// LARP's mouse settings (Larp\controls.ini): look sensitivity and inverted up and down.
void larpMouseSettings(float& sensitivity, bool& invertY);
void inputEndFrame();

uint64_t nativeFailureCount();
int nativeLastFault();             // the exception code of the last nativeCall, 0 when it returned

// console.cpp
void consoleStart();
bool consoleOpen();
void consoleToggle();
void consoleKey(int vk);   // a key went down while the console is open
void consolePrint(const std::string& line);
// Cells as the types say (a parameter letter string, or a return type); raw hex when the cells don't fit.
std::string formatCells(const char* types, const uint64_t* cells, int count);
std::vector<std::string> consoleTokens(const std::string& line);
// Argument cells for a native's parameter letters from args[first..]. Words that need the game
// (me, veh, here, $1, &0) go through lookup, which fills up to two cells or returns false.
bool consoleArgs(const char* params, const std::vector<std::string>& args, size_t first,
                 const std::function<bool(const std::string& word, char type, uint64_t out[2])>& lookup,
                 std::vector<uint64_t>& cells, std::string& error);

// trace.cpp: each returns a line for the console
std::string traceNatives(const std::string& pattern);  // a NAME, a NAME_PREFIX*, or 0x<id>
std::string traceCountStart(int seconds);
std::string traceStop();
std::string traceStatus();
void traceTick();          // script thread: ends a count when its time is up
