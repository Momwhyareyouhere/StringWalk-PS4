# StringWalk for PS4

A port of [StringWalk](https://github.com/Minionguyjpro/StringWalk) (Python/PyQt6) to the PS4,
written in C++ with the OpenOrbis toolchain. Licensed GPL-3.0 like the original.

Everything from the PC version is here: main menu with background video and music, the game
(terrain, physics, eggs, camera), pause menu over a blurred screenshot, settings (language,
resolution, FPS, hotkeys) and the LAN multiplayer lobby for 2-4 players. The lobby uses the same
network protocol, so PS4 and PC players can play together. The world comes out identical
because Python's random number generator is copied exactly.

## Install

Needs a jailbroken PS4 with GoldHEN (or another homebrew enabler).

1. Copy `IV0000-SWLK00001_00-STRINGWALK000000.pkg` to a USB stick (FAT32 or exFAT).
2. On the PS4: GoldHEN → Package Installer (or Debug Settings → Package Installer), install it.
3. Start "StringWalk PS4" from the home screen.

Settings are saved in `/data/StringWalk/` on the console.

## Controls

| Button | In menus | In game |
| --- | --- | --- |
| D-pad / left stick | move selection | walk |
| Cross | press / select | jump |
| Square, R1, R2 | | run |
| Circle | back | |
| Options | back / resume | pause |
| Touchpad | | respawn (R on PC) |

Jump, walk left/right and pause can be rebound in Settings → Hotkeys.
The "resolution" setting picks how much of the world you see (like the window size on PC).
In the lobby, select the name or IP field and press Cross to open the on-screen keyboard
(L2 once = next letter big, L2 twice = caps lock; R2 = done; hold the D-pad or Square to repeat).

## Build

    python3 tools/prepare_assets.py ../src/stringwalk assets sce_sys   # once, run inside PS4/
    make            # PS4 package (needs OpenOrbis in ~/OpenOrbis/PS4Toolchain)
    make host       # desktop test build: build/host/stringwalk, run it from this folder

The desktop build uses the keyboard: arrows/WASD, Space/Enter = Cross, Backspace = Circle,
Esc = Options, Shift = Square, R = Touchpad.
