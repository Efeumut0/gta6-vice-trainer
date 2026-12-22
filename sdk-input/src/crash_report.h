#pragma once
#include <filesystem>
#include <string_view>

// Writes crash-<time>.txt and .dmp to <folder>\crashes when the game dies of an unhandled fault, then lets whatever
// handled crashes before go on.
namespace crash_report {
void install(const std::filesystem::path& folder, const char* version);
void keep_alive();                  // puts the handler back when something replaced it; call it now and then
void remove();
void remember(std::string_view line); // the last few are written into the report
bool take_last(char* name, size_t size); // the report of the previous session's crash, once
}
