// Discord Rich Presence through the Discord client's local IPC pipe.
#pragma once

namespace discord_presence {

// Starts the background thread once. It follows menu::discord_presence_enabled().
void start();
// Asks the thread to stop; safe from DllMain (it does not wait).
void stop();

} // namespace discord_presence
