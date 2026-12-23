// What the host offers to the rest of the SDK (the game bindings in src/game).
#pragma once

#include <victory_mod_sdk.h>
#include <cstdint>
#include <string_view>
#include "update_feed.h"

namespace host {

void log(victory_mod_log_level level, const char* message);
void trace(std::string_view message);
uintptr_t title_base();
size_t title_size();
// Copies only when the whole range is readable / already writable.
bool read_memory(uintptr_t address, void* output, size_t size);
bool write_memory(uintptr_t address, const void* data, size_t size);
// A MinHook detour that stays for the life of the process.
bool install_hook(void* target, void* detour, void** original);

// Runs while a mod's callback is called from outside its on_frame (a menu row), so the hooks it
// installs are still attributed to it. owner is the token given to menu::set_current.
void enter_mod(void* owner);
void leave_mod();
void fault_mod(void* owner) noexcept;

} // namespace host

namespace menu {
bool is_open();
// True once after the menu opens: the host moves the pointer to the middle of the game.
bool take_center_request();
int transparency_percent();
void pointer_input(float x, float y, bool click, int wheel, bool down=false, bool close_only=false);

// The mod whose on_load or on_frame is running; null outside of them. Rows are added to it.
void set_current(void* owner, const char* name);
// Drops everything a mod added, before its code is unloaded.
void remove_owner(void* owner);
// Once per rendered frame, after the mods' on_frame: keys and drawing.
void frame(const victory_mod_frame* frame);
void notify(victory_menu_tone tone, const char* text);
void configure_updates(const char* installed_version, void (*request)());
void configure_links(bool (*opener)(const wchar_t* address));
void show_update(const update_feed::Event& event, bool manual);
// Bytes of the update ZIP on disk so far, of total (0 when the size is not known yet).
void update_download(uint64_t received, uint64_t total);
// The Automatic updates setting: whether the updater's scheduled checks run.
bool auto_updates_enabled();
void set_game_loaded(bool loaded);
const victory_menu_api* api();
// The "Discord durumu" setting. Safe to call from any thread.
bool discord_presence_enabled();

} // namespace menu

namespace game {

// Once per rendered frame, before the mods' on_frame.
void frame(float delta_seconds);
const victory_game_api* api();

} // namespace game
