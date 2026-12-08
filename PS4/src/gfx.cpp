#include "gfx.h"

#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "platform.h"

static FT_Library g_ft = nullptr;

bool fontInit()
{
    if (g_ft) return true;
    if (FT_Init_FreeType(&g_ft) != 0) {
        logf("FT_Init_FreeType failed");
        return false;
    }
    return true;
}

FT_Library fontLibrary() { return g_ft; }

bool Image::load(const std::string& path)
{
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) { logf("image missing: %s", path.c_str()); return false; }
    uint32_t hdr[2];
    if (fread(hdr, 1, 8, f) != 8) { fclose(f); return false; }
    w = (int)hdr[0]; h = (int)hdr[1];
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096) { fclose(f); w = h = 0; return false; }
    rgba.resize((size_t)w * h * 4);
    bool ok = fread(rgba.data(), 1, rgba.size(), f) == rgba.size();
    fclose(f);
    if (!ok) { rgba.clear(); w = h = 0; }
    return ok;
}

bool Canvas::begin(SDL_Surface* s)
{
    if (!s || !s->format || s->format->BytesPerPixel != 4) return false;
    if (SDL_MUSTLOCK(s) && SDL_LockSurface(s) != 0) return false;
    surface = s;
    px = (uint32_t*)s->pixels;
    w = s->w; h = s->h;
    pitch = s->pitch / 4;
    rs = s->format->Rshift; gs = s->format->Gshift; bs = s->format->Bshift;
    amask = s->format->Amask;
    return px != nullptr;
}

void Canvas::end()
{
    if (surface && SDL_MUSTLOCK(surface)) SDL_UnlockSurface(surface);
    surface = nullptr; px = nullptr;
}

static bool clip(int& x, int& y, int& w, int& h, int cw, int ch)
{
    if (x < 0) { w += x; x = 0; }
    if (y < 0) { h += y; y = 0; }
    if (x + w > cw) w = cw - x;
    if (y + h > ch) h = ch - y;
    return w > 0 && h > 0;
}

void Canvas::fill(int x, int y, int fw, int fh, uint32_t rgb)
{
    if (!px || !clip(x, y, fw, fh, w, h)) return;
    uint32_t c = pack(rgb);
    for (int j = 0; j < fh; j++) {
        uint32_t* row = px + (size_t)(y + j) * pitch + x;
        for (int i = 0; i < fw; i++) row[i] = c;
    }
}

void Canvas::fillA(int x, int y, int fw, int fh, uint32_t rgb, int alpha)
{
    if (!px || alpha <= 0 || !clip(x, y, fw, fh, w, h)) return;
    if (alpha >= 255) { fill(x, y, fw, fh, rgb); return; }
    // Integer blend without divisions: dst + (src - dst) * a / 256
    int a = alpha + (alpha >> 7);  // 0..256
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    int ra = r * a, ga = g * a, ba = b * a, ia = 256 - a;
    for (int j = 0; j < fh; j++) {
        uint32_t* row = px + (size_t)(y + j) * pitch + x;
        for (int i = 0; i < fw; i++) {
            uint32_t v = row[i];
            uint32_t dr = (((v >> rs) & 255) * ia + ra) >> 8;
            uint32_t dg = (((v >> gs) & 255) * ia + ga) >> 8;
            uint32_t db = (((v >> bs) & 255) * ia + ba) >> 8;
            row[i] = dr << rs | dg << gs | db << bs | amask;
        }
    }
}

void Canvas::imageRegion(const Image& img, int sx, int sy, int sw, int sh,
                         int x, int y, float scale, int alpha)
{
    if (!px || !img.loaded() || alpha <= 0 || scale <= 0) return;
    sx = std::max(0, sx); sy = std::max(0, sy);
    sw = std::min(sw, img.w - sx); sh = std::min(sh, img.h - sy);
    if (sw <= 0 || sh <= 0) return;
    int dw = std::max(1, (int)std::floor(sw * scale + .5f));
    int dh = std::max(1, (int)std::floor(sh * scale + .5f));
    if (!clip(x, y, dw, dh, w, h)) return;
    alpha = std::min(alpha, 255);
    for (int j = 0; j < dh; j++) {
        int srcY = sy + (int)((j * sh) / dh);
        const uint8_t* src = img.rgba.data() + (size_t)(srcY * img.w + sx) * 4;
        uint32_t* row = px + (size_t)(y + j) * pitch + x;
        for (int i = 0; i < dw; i++) {
            const uint8_t* p = src + (size_t)((i * sw) / dw) * 4;
            int a = (int)p[3] * alpha / 255;
            if (a <= 0) continue;
            uint32_t v = row[i];
            int dr = (v >> rs) & 255, dg = (v >> gs) & 255, db = (v >> bs) & 255;
            dr += ((int)p[0] - dr) * a / 255;
            dg += ((int)p[1] - dg) * a / 255;
            db += ((int)p[2] - db) * a / 255;
            row[i] = pack((uint32_t)dr << 16 | (uint32_t)dg << 8 | (uint32_t)db);
        }
    }
}

void Canvas::image(const Image& img, int x, int y, float scale, int alpha)
{
    imageRegion(img, 0, 0, img.w, img.h, x, y, scale, alpha);
}

void Canvas::videoFrame(const uint8_t* data, int vw, int vh, int x, int y, float scale)
{
    if (!px || !data) return;
    int dw = (int)(vw * scale + .5f), dh = (int)(vh * scale + .5f);
    int ox = x, oy = y;
    if (!clip(x, y, dw, dh, w, h)) return;
    // Source column for each screen column, computed once per frame
    static std::vector<int> xmap;
    xmap.resize((size_t)dw);
    for (int i = 0; i < dw; i++) xmap[(size_t)i] = (int)((long long)(x - ox + i) * vw / (int)(vw * scale + .5f));
    // RGB565 -> 8 bit lookup tables
    static uint32_t lut5[32], lut6[64];
    static bool lutReady = false;
    if (!lutReady) {
        for (int i = 0; i < 32; i++) lut5[i] = (uint32_t)(i * 255 / 31);
        for (int i = 0; i < 64; i++) lut6[i] = (uint32_t)(i * 255 / 63);
        lutReady = true;
    }
    int fullH = (int)(vh * scale + .5f);
    int lastSy = -1;
    uint32_t* lastRow = nullptr;
    for (int j = 0; j < dh; j++) {
        int sy = (int)((long long)(y - oy + j) * vh / fullH);
        uint32_t* rowDst = px + (size_t)(y + j) * pitch + x;
        if (sy == lastSy && lastRow) {  // same source row as the line above: copy it
            memcpy(rowDst, lastRow, (size_t)dw * 4);
            continue;
        }
        const uint16_t* rowSrc = (const uint16_t*)data + (size_t)sy * vw;
        for (int i = 0; i < dw; i++) {
            uint16_t v = rowSrc[xmap[(size_t)i]];
            rowDst[i] = lut5[v >> 11] << rs | lut6[(v >> 5) & 63] << gs | lut5[v & 31] << bs | amask;
        }
        lastSy = sy;
        lastRow = rowDst;
    }
}

Font::~Font()
{
    if (face) FT_Done_Face(face);
}

bool Font::load(const std::string& path, int size)
{
    if (FT_New_Face((FT_Library)fontLibrary(), path.c_str(), 0, &face) != 0) {
        logf("font missing: %s", path.c_str());
        return false;
    }
#ifdef SW_PS4
    // proto-include.h exposes FT_Set_Char_Size; at 72 dpi size points == size pixels.
    if (FT_Set_Char_Size(face, (FT_F26Dot6)size * 64, (FT_F26Dot6)size * 64, 72, 72) != 0) return false;
#else
    if (FT_Set_Pixel_Sizes(face, 0, (FT_UInt)size) != 0) return false;
#endif
    px = size;
    ascent = (int)(face->size->metrics.ascender >> 6);
    height = (int)(face->size->metrics.height >> 6);
    if (ascent <= 0 || ascent > size * 2) ascent = size;
    if (height <= 0 || height > size * 3) height = size * 5 / 4;
    return true;
}

static uint32_t utf8Next(const char** ps)
{
    const unsigned char* s = (const unsigned char*)*ps;
    uint32_t c = s[0];
    int n = 0;
    if (c < 0x80) { *ps += 1; return c; }
    if ((c & 0xE0) == 0xC0) { c &= 0x1F; n = 1; }
    else if ((c & 0xF0) == 0xE0) { c &= 0x0F; n = 2; }
    else if ((c & 0xF8) == 0xF0) { c &= 0x07; n = 3; }
    else { *ps += 1; return 0xFFFD; }
    for (int i = 1; i <= n; i++) {
        if ((s[i] & 0xC0) != 0x80) { *ps += 1; return 0xFFFD; }
        c = (c << 6) | (s[i] & 0x3F);
    }
    *ps += n + 1;
    return (c > 0x10FFFF || (c >= 0xD800 && c <= 0xDFFF)) ? 0xFFFD : c;
}

Font::Glyph& Font::glyph(uint32_t cp)
{
    Glyph& g = glyphs[cp & (glyphs.size() - 1)];
    if (g.used && g.cp == cp) return g;
    g.used = true; g.cp = cp;
    g.adv = px / 3; g.left = g.top = g.w = g.h = 0; g.bmp.clear();
    if (!face) return g;
    FT_UInt idx = FT_Get_Char_Index(face, cp);
    if (FT_Load_Glyph(face, idx, FT_LOAD_DEFAULT) != 0) return g;
    FT_GlyphSlot slot = face->glyph;
    if (FT_Render_Glyph(slot, FT_RENDER_MODE_NORMAL) != 0) return g;
    g.adv = (int)(slot->advance.x >> 6);
    g.left = slot->bitmap_left; g.top = slot->bitmap_top;
    const FT_Bitmap& b = slot->bitmap;
    if (b.pixel_mode != FT_PIXEL_MODE_GRAY || !b.buffer || !b.width || !b.rows) return g;
    int pitch = b.pitch < 0 ? -b.pitch : b.pitch;
    if (pitch < (int)b.width || b.width > 256 || b.rows > 256) return g;
    g.w = (int)b.width; g.h = (int)b.rows;
    g.bmp.resize((size_t)g.w * g.h);
    for (int y = 0; y < g.h; y++)
        memcpy(g.bmp.data() + (size_t)y * g.w, b.buffer + (ptrdiff_t)y * b.pitch, g.w);
    return g;
}

int Font::width(const std::string& s)
{
    int total = 0;
    const char* p = s.c_str();
    while (*p) total += glyph(utf8Next(&p)).adv;
    return total;
}

int Font::draw(Canvas& c, int x, int y, const std::string& s, uint32_t rgb, int maxW)
{
    if (!face) return 0;
    int limit = 0x7fffffff;
    if (maxW > 0 && width(s) > maxW) {
        limit = maxW - glyph(0x2026).adv;
        if (limit < 0) limit = 0;
    }
    int r = (rgb >> 16) & 255, g = (rgb >> 8) & 255, b = rgb & 255;
    int base = y + ascent;
    const char* p = s.c_str();
    int pen = 0;
    while (*p) {
        Glyph& gl = glyph(utf8Next(&p));
        if (pen + gl.adv > limit) {
            Glyph& e = glyph(0x2026);
            if (c.px) {
                int x0 = x + pen + e.left, y0 = base - e.top;
                for (int j = 0; j < e.h; j++) if (y0 + j >= 0 && y0 + j < c.h)
                    for (int i = 0; i < e.w; i++) if (x0 + i >= 0 && x0 + i < c.w) {
                        int a = e.bmp[(size_t)j * e.w + i];
                        if (!a) continue;
                        uint32_t* d = c.px + (size_t)(y0 + j) * c.pitch + x0 + i;
                        uint32_t v = *d;
                        int dr = (v >> c.rs) & 255, dg = (v >> c.gs) & 255, db = (v >> c.bs) & 255;
                        dr += (r - dr) * a / 255; dg += (g - dg) * a / 255; db += (b - db) * a / 255;
                        *d = c.pack((uint32_t)dr << 16 | (uint32_t)dg << 8 | (uint32_t)db);
                    }
            }
            return pen + e.adv;
        }
        if (c.px && gl.bmp.size()) {
            int x0 = x + pen + gl.left, y0 = base - gl.top;
            for (int j = 0; j < gl.h; j++) if (y0 + j >= 0 && y0 + j < c.h) {
                const uint8_t* src = gl.bmp.data() + (size_t)j * gl.w;
                uint32_t* row = c.px + (size_t)(y0 + j) * c.pitch;
                for (int i = 0; i < gl.w; i++) if (x0 + i >= 0 && x0 + i < c.w) {
                    int a = src[i];
                    if (!a) continue;
                    uint32_t v = row[x0 + i];
                    int dr = (v >> c.rs) & 255, dg = (v >> c.gs) & 255, db = (v >> c.bs) & 255;
                    dr += (r - dr) * a / 255; dg += (g - dg) * a / 255; db += (b - db) * a / 255;
                    row[x0 + i] = c.pack((uint32_t)dr << 16 | (uint32_t)dg << 8 | (uint32_t)db);
                }
            }
        }
        pen += gl.adv;
    }
    return pen;
}

void Canvas::text(Font& f, int tx, int ty, const std::string& s, uint32_t rgb, int maxW)
{
    f.draw(*this, tx, ty, s, rgb, maxW);
}

void Canvas::blend(int x, int y, uint32_t rgb, int a)
{
    if (!px || x < 0 || y < 0 || x >= w || y >= h || a <= 0) return;
    uint32_t* d = px + (size_t)y * pitch + x;
    if (a >= 255) { *d = pack(rgb); return; }
    a += a >> 7;  // 0..256
    int ia = 256 - a;
    uint32_t v = *d;
    uint32_t dr = (((v >> rs) & 255) * ia + ((rgb >> 16) & 255) * a) >> 8;
    uint32_t dg = (((v >> gs) & 255) * ia + ((rgb >> 8) & 255) * a) >> 8;
    uint32_t db = (((v >> bs) & 255) * ia + (rgb & 255) * a) >> 8;
    *d = dr << rs | dg << gs | db << bs | amask;
}

void Canvas::roundRect(float x, float y, float rw, float rh, float r, uint32_t rgb, int alpha)
{
    if (!px || rw <= 0 || rh <= 0 || alpha <= 0) return;
    r = std::max(0.f, std::min(r, std::min(rw, rh) / 2));
    int y0 = std::max(0, (int)std::floor(y)), y1 = std::min(h, (int)std::ceil(y + rh));
    uint32_t solid = pack(rgb);
    for (int j = y0; j < y1; j++) {
        float cy = j + 0.5f;
        float covY = std::min(1.f, std::min(cy + 0.5f, y + rh) - std::max(cy - 0.5f, y));
        if (covY <= 0) continue;
        // Horizontal inset of this row: only rows inside the corner bands are rounded
        float inset = 0;
        float dy = cy < y + r ? y + r - cy : cy > y + rh - r ? cy - (y + rh - r) : 0;
        if (dy > 0) inset = r - std::sqrt(std::max(0.f, r * r - dy * dy));
        float left = x + inset, right = x + rw - inset;
        int i0 = std::max(0, (int)std::floor(left)), i1 = std::min(w, (int)std::ceil(right));
        if (i1 <= i0) continue;
        uint32_t* row = px + (size_t)j * pitch;
        for (int i = i0; i < i1; i++) {
            float cov = std::min((float)(i + 1), right) - std::max((float)i, left);  // edge anti-aliasing
            if (cov >= 1.f && covY >= 1.f && alpha >= 255) { row[i] = solid; continue; }
            if (cov > 1.f) cov = 1.f;
            int a = (int)(alpha * cov * covY + 0.5f);
            if (a > 0) blend(i, j, rgb, a);
        }
        // Fully solid rows between the edges are written directly above; translucent ones blend
    }
}

void Canvas::blitRect(const Image& img, int sx, int sy, int sw, int sh, int x0, int y0, int x1, int y1)
{
    if (!px || !img.loaded() || sw <= 0 || sh <= 0 || x1 <= x0 || y1 <= y0) return;
    int dw = x1 - x0, dh = y1 - y0;
    int cx0 = std::max(0, x0), cy0 = std::max(0, y0);
    int cx1 = std::min(w, x1), cy1 = std::min(h, y1);
    for (int j = cy0; j < cy1; j++) {
        int srcY = sy + (int)((long long)(j - y0) * sh / dh);
        if (srcY < 0 || srcY >= img.h) continue;
        uint32_t* row = px + (size_t)j * pitch;
        for (int i = cx0; i < cx1; i++) {
            int srcX = sx + (int)((long long)(i - x0) * sw / dw);
            if (srcX < 0 || srcX >= img.w) continue;
            const uint8_t* p = img.rgba.data() + ((size_t)srcY * img.w + srcX) * 4;
            int a = p[3];
            if (!a) continue;
            uint32_t c = (uint32_t)p[0] << 16 | (uint32_t)p[1] << 8 | p[2];
            if (a == 255) row[i] = pack(c);
            else blend(i, j, c, a);
        }
    }
}

// Three box-blur passes approximate a gaussian blur.
static void boxBlur(std::vector<uint32_t>& img, int w, int h, int radius, int rs, int gs, int bs)
{
    if (radius < 1) return;
    std::vector<uint32_t> tmp(img.size());
    auto pass = [&](const std::vector<uint32_t>& src, std::vector<uint32_t>& dst, bool horizontal) {
        int len = horizontal ? w : h, lines = horizontal ? h : w;
        for (int l = 0; l < lines; l++) {
            auto at = [&](int k) -> uint32_t {
                k = k < 0 ? 0 : k >= len ? len - 1 : k;
                return horizontal ? src[(size_t)l * w + k] : src[(size_t)k * w + l];
            };
            int sr = 0, sg = 0, sb = 0, n = 2 * radius + 1;
            for (int k = -radius; k <= radius; k++) {
                uint32_t v = at(k);
                sr += (v >> rs) & 255; sg += (v >> gs) & 255; sb += (v >> bs) & 255;
            }
            for (int k = 0; k < len; k++) {
                uint32_t out = (uint32_t)(sr / n) << rs | (uint32_t)(sg / n) << gs | (uint32_t)(sb / n) << bs;
                if (horizontal) dst[(size_t)l * w + k] = out; else dst[(size_t)k * w + l] = out;
                uint32_t add = at(k + radius + 1), sub = at(k - radius);
                sr += (int)((add >> rs) & 255) - (int)((sub >> rs) & 255);
                sg += (int)((add >> gs) & 255) - (int)((sub >> gs) & 255);
                sb += (int)((add >> bs) & 255) - (int)((sub >> bs) & 255);
            }
        }
    };
    for (int i = 0; i < 3; i++) {
        pass(img, tmp, true);
        pass(tmp, img, false);
    }
}

void Snapshot::capture(const Canvas& c, int radius)
{
    if (!c.px) return;
    w = c.w / 2;
    h = c.h / 2;
    px.resize((size_t)w * h);
    for (int y = 0; y < h; y++) {
        const uint32_t* a = c.px + (size_t)(y * 2) * c.pitch;
        const uint32_t* b = a + c.pitch;
        for (int x = 0; x < w; x++) {
            uint32_t p[4] = {a[x * 2], a[x * 2 + 1], b[x * 2], b[x * 2 + 1]};
            int r = 0, g = 0, bl = 0;
            for (uint32_t v : p) { r += (v >> c.rs) & 255; g += (v >> c.gs) & 255; bl += (v >> c.bs) & 255; }
            px[(size_t)y * w + x] = (uint32_t)(r / 4) << c.rs | (uint32_t)(g / 4) << c.gs | (uint32_t)(bl / 4) << c.bs;
        }
    }
    boxBlur(px, w, h, radius, c.rs, c.gs, c.bs);
}

void Snapshot::draw(Canvas& c) const
{
    if (!c.px || !valid()) return;
    for (int y = 0; y < c.h; y++) {
        const uint32_t* src = px.data() + (size_t)std::min(h - 1, y * h / c.h) * w;
        uint32_t* dst = c.px + (size_t)y * c.pitch;
        for (int x = 0; x < c.w; x++) dst[x] = src[std::min(w - 1, x * w / c.w)] | c.amask;
    }
}

std::vector<std::string> Font::wrap(const std::string& s, int maxW)
{
    std::vector<std::string> lines;
    std::string line, word;
    auto flushWord = [&]() {
        if (word.empty()) return;
        std::string candidate = line.empty() ? word : line + " " + word;
        if (!line.empty() && width(candidate) > maxW) {
            lines.push_back(line);
            line = word;
        } else {
            line = candidate;
        }
        word.clear();
    };
    for (char ch : s) {
        if (ch == ' ') flushWord();
        else if (ch == '\n') { flushWord(); lines.push_back(line); line.clear(); }
        else word += ch;
    }
    flushWord();
    if (!line.empty() || lines.empty()) lines.push_back(line);
    return lines;
}
