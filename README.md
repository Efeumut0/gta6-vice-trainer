# GTA 6 Vice Trainer

An in-game trainer for GTA VI with a Turkish menu and keyboard and mouse controls.

## Compatibility

Trainer version **0.13.0** targets the Windows x64 launcher setups running Xbox Scarlett game build **1.0.2.1** (1794606036).

| Launcher | Local gameplay test |
|---|---|
| LARP | Works on the latest LARP release tested, including the extra actions. |
| Darner | Works on the latest Darner build installed on the test PC. |
| JustCity | Works on the latest JustCity build installed on the test PC. |

## Installation

Download the Windows ZIP from [Releases](https://github.com/Efeumut0/gta6-vice-trainer/releases).

1. Close the game and launcher.
2. If you are upgrading an older copy, back up and remove `gta6-mod-sdk/CheatMenuMod.dll` from the destination. The current menu DLL is `gta6-mod-sdk/GTA6ViceTrainer.dll`.
3. Copy the contents of the package's `mods` folder into your launcher's mod folder.
4. Start the game as usual. For the LARP Series S preset, use `series-s.cmd`.

| Launcher | Mod folder |
|---|---|
| LARP | `Larp\mods` under the game directory |
| Darner | `%LOCALAPPDATA%\darner\mods` |
| JustCity | `%LOCALAPPDATA%\JustCity\mods` |

## Controls

- **F5** opens or closes the trainer. Drag the title bar to move it. The panel keeps its position until the game closes.
- Use **Q / E** or click a tab to switch categories.
- Use **↑ / ↓** to select a row, **← / →** to change a value, and **Enter** to apply it. Rows and adjustment buttons also work with the mouse.
- For vehicle actions, point the camera at a car and choose **Araç → Baktığım aracı seç**. Check the displayed model before applying an action. Choose **Araç hedefini bırak** to clear the target.

## Updates

Run `powershell -NoProfile -File .\Update.ps1` from the extracted package to check the signature and see the latest version. Run it with `-Mode Install` to install the verified release after closing the game. For LARP, add `-LarpMods <path-to-Larp-mods>`. The updater backs up installed DLLs before replacing them. Keep `ReleasePublicKey.xml` next to the script.

## Build from source

On Windows, run `pwsh -File scripts/build.ps1` with Visual Studio 2022, CMake and Git installed. To create the Windows ZIP and manifest locally, run `python scripts/package.py v0.13.0`. See [BUILDING.txt](BUILDING.txt) for requirements.

## Credits

- **KillianG** for [GTA 6 Cheat Menu](https://github.com/KillianG/gta6-cheat-menu) and [Victory Mod SDK](https://github.com/KillianG/gta6-mod-sdk), which the trainer builds on.
- **Ethan Aldrich (0x000NULL)** for [ViceHook](https://github.com/0x000NULL/vicehook), used to access the game's script functions.
- **oakboat and the gta6master contributors** for the vehicle identity, lock, and tracker references in [gta6master](https://github.com/oakboat/gta6master).
- **modpapi and the ScriptHook VI contributors** for the native signatures and vehicle records in [ScriptHook VI](https://github.com/modpapi/scripthook-vi).
- **ghstace and the GHST Trainer contributors** for the look-target example in [GHST Trainer](https://github.com/ghstace/ghst-trainer).
