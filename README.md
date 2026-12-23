# GTA 6 Vice Trainer

An in-game trainer for GTA VI with English, Turkish, Portuguese and Russian menus, customizable keyboard shortcuts, and mouse controls.

**Made for GTA VI version 1.0.2.1 (Xbox Series build). Other game versions are not supported.**

**[Join our Discord server](https://discord.gg/uyMfgJn3vf)** for new releases, help, bug reports and suggestions.

## Compatibility

The trainer runs on Windows x64 and uses memory addresses specific to game version 1.0.2.1 (Xbox Series build, `6AF783D4`). To check your version, open `appxmanifest.xml` in the game folder and look for `Version="1.0.2.1"` on the `Identity` line.

Releases are tested on VODKA. LARP is no longer tested. Darner and JustCity load the same mod files but are not tested either.

## Installation

Download the Windows ZIP from [Releases](https://github.com/Efeumut0/gta6-vice-trainer/releases).

1. Close the game and launcher.
2. If you are upgrading an older copy, back up and remove `gta6-mod-sdk/CheatMenuMod.dll` from the destination. The current menu DLL is `gta6-mod-sdk/GTA6ViceTrainer.dll`.
3. Copy the contents of the package's `mods` folder into your launcher's mod folder.
4. Start the game as usual.

For VODKA, the mod folder is the `mods` folder next to `vodka.exe`. Create it if it is not there. VODKA loads the `.dll` files in it before the game starts. After copying, it holds at least these files:

```
vodka.exe
mods\PlayerVitals.dll
mods\gta6-mod-sdk.dll
mods\gta6-mod-sdk\GTA6ViceTrainer.dll
mods\gta6-mod-sdk\updater\Update.ps1
```

Check that VODKA's `LARP_NO_MODS` setting is not `1`, because that turns mod loading off. Logs are written to `mods\PlayerVitals.log` and `mods\gta6-mod-sdk\gta6-mod-sdk.log`. Each game start also gets one combined log, named by date and time, in `mods\gta6-mod-sdk\logs`. The newest 10 are kept. Attach the newest one to a bug report.

| Launcher | Mod folder |
|---|---|
| VODKA | `mods` next to `vodka.exe` |
| LARP (not tested) | `Larp\mods` under the game directory |
| Darner | `%LOCALAPPDATA%\darner\mods` |
| JustCity | `%LOCALAPPDATA%\JustCity\mods` |

## Controls

- By default, **F5** opens or closes the trainer. Drag the title bar to move it. The panel keeps its position until the game closes.
- Use **Q / E** or click a tab to switch categories. The default keys are **↑ / ↓** to select, **← / →** to adjust, and **Enter** to apply.
- Open **Ayarlar / Settings** to change the language, remap menu controls, or set a shortcut for any trainer action. A shortcut applies the action's selected value, including when the panel is closed. Press **Esc** to cancel assignment or **Backspace** to clear an action shortcut. Language and key bindings are saved across sessions.
- For vehicle actions, point the camera at a car and choose **Araç → Baktığım aracı seç**. Check the displayed model before applying an action. Choose **Araç hedefini bırak** to clear the target.

## Emote wheel

**Movement → Emote wheel** (experimental) adds the dances of [VI Emotes](https://github.com/skicarver522/VI-Emotes). It is off by default. The code is built into the trainer, but the animations, pictures and music are not. The first time you switch the wheel on, the trainer asks to download them (566 MB) from the VI Emotes releases on GitHub. Nothing is downloaded until you press the row a second time.

The download runs while you play, with its progress at the top left. A lost connection or a closed game costs nothing: it carries on from where it was. Press the row twice while it runs to stop it. The file's SHA-256 is checked before anything is unpacked, only the dance files are taken out of it, and the wheel switches itself on when they are in `mods\VIEmotes`. This needs 1.2 GB of free space, about half of which is given back at the end.

To do it by hand, take the `vi_emotes` folder out of the `scripts` folder of `VI-Emotes-v2.0.1.zip` and put it in your mod folder as `VIEmotes`. Do not install the VI Emotes mod itself next to the trainer.

Hold **B**, or **D-pad left** on a pad, pick a dance and let go. Walk to stop.

## Updates

Automatic updates are on by default and can be turned off in **Settings → Automatic updates**. While on, the trainer starts checking about three seconds after startup, checks again every ten minutes, and downloads a newer signed release when available. **Settings → Download update** starts the same check on demand, whether automatic updates are on or off. Top-screen notices show the version being downloaded and when the package is ready. The F5 label continues to show the running version while an update is pending. Installation waits until the game closes, and the next launch shows the completed version change.

Run `powershell -NoProfile -File .\Update.ps1` from the extracted package to check the signature and see the latest version. Run it with `-Mode Install` to install the verified release after closing the game. For VODKA, add `-LarpMods <path-to-vodka-mods>`, for example `-LarpMods "C:\VODKA\mods"`. The parameter name dates from LARP but takes any mod folder. The updater started from the trainer passes its own folder. The updater backs up installed DLLs before replacing them. Keep `ReleasePublicKey.xml` next to the script.

## Build from source

On Windows, run `pwsh -File scripts/build.ps1` with Visual Studio 2022, CMake and Git installed. See [BUILDING.txt](BUILDING.txt) for requirements.

## Credits

- **KillianG** for [GTA 6 Cheat Menu](https://github.com/KillianG/gta6-cheat-menu) and [Victory Mod SDK](https://github.com/KillianG/gta6-mod-sdk), which the trainer builds on.
- **Ethan Aldrich (0x000NULL)** for [ViceHook](https://github.com/0x000NULL/vicehook), used to access the game's script functions.
- **oakboat and the gta6master contributors** for the vehicle identity, lock, tracker, fuel, nitrous, relationship, and criminal record references in [gta6master](https://github.com/oakboat/gta6master).
- **modpapi and the ScriptHook VI contributors** for the native signatures and vehicle records in [ScriptHook VI](https://github.com/modpapi/scripthook-vi).
- **ACDevkit, Kyuhl and the Kerosene contributors** for the map fog method and the place list in [Kerosene](https://github.com/ACDevkit/Kerosene).
- **Dev-gu and the Riptide contributors** for the methods and game addresses behind many of the player, police, vehicle, weather and bank features in [Riptide](https://github.com/Dev-gu/Riptide), which is based on Kerosene.
- **Senescento** for telling hits apart from story events in [VI - Damage Received Modifier](https://github.com/Senescento/VI-DamageReceivedModifier), used by the damage taken setting.
- **skicarver522 and the VI Emotes contributors** for the emote wheel, its dance engine and gameplay in [VI Emotes](https://github.com/skicarver522/VI-Emotes). The animations, pictures and music are not included.
- **gtadb.org and contributors** for the place positions in [GTA VI Landmarks Data](https://map.gtadb.org) (CC BY 4.0), used by the place discovery tour.
- **NotHGM and contributors** for weapon type names in [gta6-hash-database](https://github.com/NotHGM/gta6-hash-database).
- **ghstace and the GHST Trainer contributors** for the look-target and nitrous examples in [GHST Trainer](https://github.com/ghstace/ghst-trainer).
