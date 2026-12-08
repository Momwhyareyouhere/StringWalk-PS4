#pragma once
// Tiny software 2D layer: SDL surface + FreeType text, no GPU or SDL_ttf dependency.
#include <cstdint>
#include <string>
#include <vector>
#ifdef SW_PS4
// OpenOrbis ships FreeType declarations in proto-include.h (its freetype.h is docs-only).
#include <proto-include.h>
#else
#include <ft2build.h>
#include FT_FREETYPE_H
#endif

struct SDL_Surface;

// FreeType is initialised once by fontInit() after the PS4 FreeType module is loaded.
bool fontInit();
FT_Library fontLibrary();

struct Image {
    int w = 0, h = 0;
    std::vector<uint8_t> rgba;  // w*h*4, straight alpha
    bool load(const std::string& path);
    bool loaded() const { return w > 0 && h > 0; }
};

struct Canvas {
    SDL_Surface* surface = nullptr;
    uint32_t* px = nullptr;
    int w = 0, h = 0, pitch = 0;
    int rs = 16, gs = 8, bs = 0;
    uint32_t amask = 0xff000000u;

    bool begin(SDL_Surface* s);
    void end();
    uint32_t pack(uint32_t rgb, uint8_t a = 255) const {
        return ((rgb & 0xff0000u) >> 16) << rs | ((rgb & 0xff00u) >> 8) << gs |
               (rgb & 0xffu) << bs | ((uint32_t)a << 24 & amask);
    }
    void fill(int x, int y, int fw, int fh, uint32_t rgb);
    void fillA(int x, int y, int fw, int fh, uint32_t rgb, int alpha);
    void image(const Image& img, int x, int y, float scale = 1.f, int alpha = 255);
    void imageRegion(const Image& img, int sx, int sy, int sw, int sh,
                     int x, int y, float scale = 1.f, int alpha = 255);
    // rgb565 frame (lobby video), nearest-neighbour scaled.
    void videoFrame(const uint8_t* data, int vw, int vh, int x, int y, float scale);
    void text(class Font& f, int x, int y, const std::string& s, uint32_t rgb, int maxW = 0);

    // Blend one pixel (alpha 0..255)
    void blend(int x, int y, uint32_t rgb, int alpha);
    // Anti-aliased rounded rectangle, optionally translucent (Qt border-radius look)
    void roundRect(float x, float y, float w, float h, float r, uint32_t rgb, int alpha = 255);
    // Nearest-neighbour copy of an image region onto the screen rectangle [x0,x1) x [y0,y1),
    // so neighbouring tiles always meet without gaps at any scale
    void blitRect(const Image& img, int sx, int sy, int sw, int sh, int x0, int y0, int x1, int y1);
};

// Blurred copy of the screen for the pause menu background (blur_pixmap in the PC version).
struct Snapshot {
    int w = 0, h = 0;               // half the screen size
    std::vector<uint32_t> px;       // canvas pixel format
    void capture(const Canvas& c, int radius);
    void draw(Canvas& c) const;     // stretched over the whole screen
    bool valid() const { return w > 0; }
    void clear() { w = h = 0; px.clear(); }
};

struct Font {
    FT_Face face = nullptr;
    int px = 24, ascent = 24, height = 30;
    struct Glyph { uint32_t cp = 0; bool used = false; int adv = 0, left = 0, top = 0, w = 0, h = 0; std::vector<uint8_t> bmp; };
    std::vector<Glyph> glyphs;  // direct-mapped cache, 1024 slots

    Font() { glyphs.resize(1024); }
    ~Font();
    bool load(const std::string& path, int size);
    int width(const std::string& s);
    int draw(Canvas& c, int x, int y, const std::string& s, uint32_t rgb, int maxW = 0);
    // Word-wrapped lines that fit in maxW pixels
    std::vector<std::string> wrap(const std::string& s, int maxW);
    Glyph& glyph(uint32_t cp);
};
