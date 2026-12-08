# StringWalk (PC + PS4)

This is a fork of [StringWalk](https://github.com/Minionguyjpro/StringWalk) by Minionguyjpro,
a 2D game written in Python with PyQt6. This fork adds:

- **Controller support** for the PC version (play and navigate the menus with a gamepad)
- **A PS4 port** in the [`PS4`](PS4) folder: the full game rewritten in C++ for jailbroken
  PS4 consoles, built with the OpenOrbis toolchain

Like the original, everything here is licensed under GPL-3.0 (see [LICENSE](LICENSE)).

## PC version

Needs Python 3.11 or newer.

    pip install .
    stringwalk

## PS4 version

Everything from the PC version is in the port: main menu with background video and music, the
game (terrain, physics, eggs, camera), pause menu, settings (language, resolution, FPS, hotkeys)
and the LAN multiplayer lobby for 2-4 players. The lobby uses the same network protocol as the
PC version, so PS4 and PC players can play together, and the world comes out identical on both.

### Install

Needs a jailbroken PS4 with GoldHEN (or another homebrew enabler).

1. Copy `IV0000-SWLK00001_00-STRINGWALK000000.pkg` to a USB stick (FAT32 or exFAT), or send it
   to the console over FTP.
2. On the PS4: GoldHEN → Package Installer, install it.
3. Start "StringWalk PS4" from the home screen.

Settings are saved in `/data/StringWalk/` on the console. For multiplayer with a PC host, port
50555 (TCP) must be open in the host's firewall.

### Controls

| Button | In menus | In game |
| --- | --- | --- |
| D-pad / left stick | move selection | walk |
| Cross | press / select | jump |
| Square, R1, R2 | | run |
| Circle | back | |
| Options | back / resume | pause |
| Touchpad | | respawn (R on PC) |

Jump, walk left/right and pause can be rebound in Settings → Hotkeys.
In the lobby, select the name or IP field and press Cross to open the on-screen keyboard:
L2 once = next letter big, L2 twice = caps lock, Square = delete, Triangle = space,
R2 = done, Circle = cancel.

### Build

Needs the [OpenOrbis PS4 Toolchain](https://github.com/OpenOrbis/OpenOrbis-PS4-Toolchain)
(default location `~/OpenOrbis/PS4Toolchain`, or set `OO_PS4_TOOLCHAIN`), plus Python 3 with
Pillow and ffmpeg for converting the assets.

    cd PS4
    python3 tools/prepare_assets.py ../src/stringwalk assets sce_sys   # once
    make            # PS4 package (.pkg)
    make host       # desktop test build: build/host/stringwalk, run it from the PS4 folder

The desktop test build uses the keyboard: arrows/WASD, Space/Enter = Cross, Backspace = Circle,
Esc = Options, Shift = Square, R = Touchpad.
