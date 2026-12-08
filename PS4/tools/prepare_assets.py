#!/usr/bin/env python3
"""
Convert StringWalk's assets into formats the PS4 port can load without extra libraries.

    sprites (PNG)  -> .rgba   8-byte header (width, height as little-endian uint32) + RGBA pixels
    icons (SVG)    -> .rgba   rendered with rsvg-convert, then as above
    audio (MP3)    -> .pcm    raw signed 16-bit little-endian, 48 kHz, stereo (what sceAudioOut wants)
    video (MP4)    -> .vid    16-byte header (width, height, fps, frames) + RGB565 frames
    JSON           -> copied (translations, entity definitions)
    fonts          -> Noto Sans (SIL Open Font License) from the system

Usage: prepare_assets.py <StringWalk/src/stringwalk> <output assets dir> <output sce_sys dir>
Needs ffmpeg and rsvg-convert.
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile

VIDEO_W, VIDEO_H, VIDEO_FPS = 640, 360, 15
ICON_PX = 90  # sound/mute icon size on the 1080p UI (60 px button at 1.5x UI scale)
FONT_DIR = "/usr/share/fonts/noto"
FONTS = ["NotoSans-Regular.ttf", "NotoSans-Bold.ttf", "NotoSans-Italic.ttf"]


def run(cmd, **kw):
    subprocess.run(cmd, check=True, **kw)


def ffmpeg_raw(src, extra_args, pix_fmt):
    out = subprocess.run(
        ["ffmpeg", "-v", "error", "-i", src, *extra_args, "-f", "rawvideo", "-pix_fmt", pix_fmt, "-"],
        check=True, stdout=subprocess.PIPE,
    )
    return out.stdout


def image_size(src):
    out = subprocess.run(
        ["ffprobe", "-v", "error", "-select_streams", "v:0", "-show_entries", "stream=width,height",
         "-of", "csv=p=0", src],
        check=True, stdout=subprocess.PIPE, text=True,
    )
    w, h = out.stdout.strip().split(",")[:2]
    return int(w), int(h)


def write_rgba(src_png, dst):
    w, h = image_size(src_png)
    pixels = ffmpeg_raw(src_png, [], "rgba")
    assert len(pixels) == w * h * 4, f"{src_png}: unexpected size"
    with open(dst, "wb") as f:
        f.write(struct.pack("<II", w, h))
        f.write(pixels)


def convert_audio(src, dst):
    run(["ffmpeg", "-v", "error", "-y", "-i", src, "-ar", "48000", "-ac", "2", "-f", "s16le", "-acodec", "pcm_s16le", dst])


def convert_video(src, dst):
    frames = ffmpeg_raw(
        src,
        ["-an", "-vf", f"fps={VIDEO_FPS},scale={VIDEO_W}:{VIDEO_H}:flags=area"],
        "rgb565le",
    )
    frame_size = VIDEO_W * VIDEO_H * 2
    count = len(frames) // frame_size
    with open(dst, "wb") as f:
        f.write(struct.pack("<IIII", VIDEO_W, VIDEO_H, VIDEO_FPS, count))
        f.write(frames[: count * frame_size])


def make_icon0(game_dir, dst_png):
    """512x512 PS4 home screen icon: the game's own icon (stringwalk.ico, 256x256 pixel art),
    doubled without smoothing, on a white background (the console shows transparency as black)."""
    run([
        "ffmpeg", "-v", "error", "-y",
        "-f", "lavfi", "-i", "color=c=white:s=512x512",
        "-i", os.path.join(game_dir, "assets", "stringwalk.ico"),
        "-filter_complex", "[1:v]scale=512:512:flags=neighbor[i];[0:v][i]overlay=0:0",
        "-frames:v", "1", dst_png,
    ])


def make_pic1(game_dir, dst_png):
    """1920x1080 background shown behind the icon on the home screen: first frame of the lobby video."""
    run([
        "ffmpeg", "-v", "error", "-y", "-i", os.path.join(game_dir, "assets", "video", "lobby.mp4"),
        "-vf", "scale=1920:1080", "-frames:v", "1", dst_png,
    ])


def main():
    if len(sys.argv) != 4:
        print(__doc__)
        sys.exit(1)
    game_dir, out_dir, sce_sys = (os.path.abspath(p) for p in sys.argv[1:])

    if os.path.isdir(out_dir):
        shutil.rmtree(out_dir)
    for sub in ("sprites", "icons", "fonts", "audio/music", "audio/sfx", "video", "i18n", "config/entity"):
        os.makedirs(os.path.join(out_dir, sub), exist_ok=True)

    sprites = os.path.join(game_dir, "assets", "sprites")
    for name in sorted(os.listdir(sprites)):
        if name.endswith(".png"):
            write_rgba(os.path.join(sprites, name), os.path.join(out_dir, "sprites", name[:-4] + ".rgba"))

    with tempfile.TemporaryDirectory() as tmp:
        for name in ("sound", "mute"):
            png = os.path.join(tmp, name + ".png")
            run(["rsvg-convert", "-w", str(ICON_PX), "-h", str(ICON_PX), "-o", png,
                 os.path.join(game_dir, "assets", "icons", name + ".svg")])
            write_rgba(png, os.path.join(out_dir, "icons", name + ".rgba"))

    for font in FONTS:
        shutil.copy(os.path.join(FONT_DIR, font), os.path.join(out_dir, "fonts", font))
    ofl = "/usr/share/licenses/noto-fonts/LICENSE"
    if os.path.exists(ofl):
        shutil.copy(ofl, os.path.join(out_dir, "fonts", "OFL.txt"))

    convert_audio(os.path.join(game_dir, "assets", "audio", "music", "lobby.mp3"),
                  os.path.join(out_dir, "audio", "music", "lobby.pcm"))
    convert_audio(os.path.join(game_dir, "assets", "audio", "sfx", "button_click.mp3"),
                  os.path.join(out_dir, "audio", "sfx", "button_click.pcm"))
    convert_video(os.path.join(game_dir, "assets", "video", "lobby.mp4"),
                  os.path.join(out_dir, "video", "lobby.vid"))

    i18n = os.path.join(game_dir, "i18n")
    for name in sorted(os.listdir(i18n)):
        if name.endswith(".json"):
            shutil.copy(os.path.join(i18n, name), os.path.join(out_dir, "i18n", name))

    entity_dir = os.path.join(game_dir, "config", "entity")
    for name in sorted(os.listdir(entity_dir)):
        if name.endswith(".json"):
            shutil.copy(os.path.join(entity_dir, name), os.path.join(out_dir, "config", "entity", name))

    # Default settings for the console: a TV is always 1080p and 60 Hz, so the "resolution" setting
    # picks how much of the world is visible (like the window size on PC) and FPS offers 30 or 60.
    with open(os.path.join(game_dir, "config", "config.json"), encoding="utf-8") as f:
        config = json.load(f)
    config["resolutions"] = ["960x540", "1280x720", "1600x900", "1920x1080"]
    config["current_resolution"] = "1280x720"
    config["framerates"] = ["30", "60"]
    config["current_fps"] = "60"
    with open(os.path.join(out_dir, "config", "config.json"), "w", encoding="utf-8") as f:
        json.dump(config, f, ensure_ascii=False, indent=4)

    # The entity list is read from this index (no directory listing needed on the console)
    entities = sorted(n for n in os.listdir(entity_dir) if n.endswith(".json"))
    with open(os.path.join(out_dir, "config", "entity", "index.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(entities) + "\n")
    with open(os.path.join(out_dir, "i18n", "index.txt"), "w", encoding="utf-8") as f:
        f.write("\n".join(sorted(n for n in os.listdir(i18n) if n.endswith(".json"))) + "\n")

    os.makedirs(sce_sys, exist_ok=True)
    make_icon0(game_dir, os.path.join(sce_sys, "icon0.png"))
    make_pic1(game_dir, os.path.join(sce_sys, "pic1.png"))
    print("Assets ready in", out_dir)


if __name__ == "__main__":
    main()
