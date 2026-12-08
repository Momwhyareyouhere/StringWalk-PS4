#include "textinput.h"

#include <algorithm>
#include <cctype>
#include <vector>

#include "platform.h"

namespace {

enum Special { KEY_CHAR = 0, KEY_SHIFT, KEY_SPACE, KEY_DELETE, KEY_OK };

struct Key {
    std::string lower, upper;  // what the key types
    Special special = KEY_CHAR;
    int span = 1;              // width in key units
};

std::vector<std::vector<Key>> rows;

void buildLayout()
{
    if (!rows.empty()) return;
    const char* charRows[] = {"1234567890", "qwertyuiop", "asdfghjkl.", "zxcvbnm-_!"};
    for (const char* r : charRows) {
        std::vector<Key> row;
        for (const char* p = r; *p; p++) {
            Key k;
            k.lower = std::string(1, *p);
            k.upper = std::string(1, (char)toupper((unsigned char)*p));
            row.push_back(k);
        }
        rows.push_back(row);
    }
    std::vector<Key> bottom(4);
    bottom[0].special = KEY_SHIFT;  bottom[0].span = 2;
    bottom[1].special = KEY_SPACE;  bottom[1].span = 4;
    bottom[2].special = KEY_DELETE; bottom[2].span = 2;
    bottom[3].special = KEY_OK;     bottom[3].span = 2;
    rows.push_back(bottom);
}

bool isOpen = false;
bool finished = false;
bool wasAccepted = false;
// Shift like a phone keyboard: one press = next letter only, second press = caps lock
enum ShiftMode { SHIFT_OFF = 0, SHIFT_ONCE, SHIFT_LOCK };
ShiftMode shift = SHIFT_OFF;
std::string title;
std::string text;
int maxLength = 16;
int row = 1, col = 0;

int codepoints(const std::string& s)
{
    int n = 0;
    for (unsigned char c : s) if ((c & 0xC0) != 0x80) n++;
    return n;
}

void popCodepoint(std::string& s)
{
    while (!s.empty()) {
        unsigned char c = (unsigned char)s.back();
        s.pop_back();
        if ((c & 0xC0) != 0x80) break;
    }
}

void type(const std::string& s)
{
    if (codepoints(text) < maxLength) text += s;
}

void close(bool accept)
{
    isOpen = false;
    finished = true;
    wasAccepted = accept;
}

void toggleShift()
{
    shift = shift == SHIFT_OFF ? SHIFT_ONCE : shift == SHIFT_ONCE ? SHIFT_LOCK : SHIFT_OFF;
}

// Hold-to-repeat: fires on the press, then after 0.35 s every 0.07 s while held
struct Repeat {
    uint64_t pressedAt = 0, lastFire = 0;
    bool fire(bool held, bool pressed)
    {
        uint64_t now = nowMicros();
        if (pressed) { pressedAt = lastFire = now; return true; }
        if (!held) return false;
        if (now - pressedAt >= 350000 && now - lastFire >= 70000) { lastFire = now; return true; }
        return false;
    }
};
Repeat repUp, repDown, repLeft, repRight, repDelete;

void press(const Key& k)
{
    switch (k.special) {
    case KEY_CHAR:
        type(shift != SHIFT_OFF ? k.upper : k.lower);
        if (shift == SHIFT_ONCE) shift = SHIFT_OFF;  // one big letter, then back to small
        break;
    case KEY_SHIFT: toggleShift(); break;
    case KEY_SPACE: type(" "); break;
    case KEY_DELETE: popCodepoint(text); break;
    case KEY_OK: close(true); break;
    }
}

// Left edge of a key in key units, to keep the column when moving between rows
int unitStart(int r, int c)
{
    int u = 0;
    for (int i = 0; i < c; i++) u += rows[(size_t)r][(size_t)i].span;
    return u;
}

int colAtUnit(int r, int unit)
{
    int u = 0;
    for (size_t i = 0; i < rows[(size_t)r].size(); i++) {
        u += rows[(size_t)r][i].span;
        if (unit < u) return (int)i;
    }
    return (int)rows[(size_t)r].size() - 1;
}

std::string keyLabel(const Key& k)
{
    switch (k.special) {
    case KEY_CHAR: return shift != SHIFT_OFF ? k.upper : k.lower;
    case KEY_SHIFT: return shift == SHIFT_OFF ? "ABC" : shift == SHIFT_ONCE ? "ABC 1x" : "CAPS";
    case KEY_SPACE: return "Space";
    case KEY_DELETE: return "Delete";
    case KEY_OK: return "OK";
    }
    return "";
}

}  // namespace

namespace TextInput {

bool open(Kind kind, const std::string& t, const std::string& current, int maxLen)
{
    if (isOpen) return false;
    buildLayout();
    title = t;
    text = current;
    maxLength = maxLen;
    shift = SHIFT_OFF;
    finished = false;
    // IP addresses start on the number row, names on the letters
    row = kind == ADDRESS ? 0 : 1;
    col = 0;
    isOpen = true;
    return true;
}

bool active() { return isOpen; }

void handle(const InputState& in)
{
    if (!isOpen) return;
    int nRows = (int)rows.size();
    bool up = repUp.fire(in.anyHeld({BTN_UP, BTN_STICK_UP}), in.anyPressed({BTN_UP, BTN_STICK_UP}));
    bool down = repDown.fire(in.anyHeld({BTN_DOWN, BTN_STICK_DOWN}), in.anyPressed({BTN_DOWN, BTN_STICK_DOWN}));
    bool left = repLeft.fire(in.anyHeld({BTN_LEFT, BTN_STICK_LEFT}), in.anyPressed({BTN_LEFT, BTN_STICK_LEFT}));
    bool right = repRight.fire(in.anyHeld({BTN_RIGHT, BTN_STICK_RIGHT}), in.anyPressed({BTN_RIGHT, BTN_STICK_RIGHT}));
    if (up || down) {
        int unit = unitStart(row, col);
        row = (row + (up ? -1 : 1) + nRows) % nRows;
        col = colAtUnit(row, unit);
    }
    int nCols = (int)rows[(size_t)row].size();
    if (left) col = (col - 1 + nCols) % nCols;
    if (right) col = (col + 1) % nCols;

    if (in.wasPressed(BTN_CROSS)) press(rows[(size_t)row][(size_t)col]);
    if (!isOpen) return;
    if (repDelete.fire(in.isHeld(BTN_SQUARE), in.wasPressed(BTN_SQUARE))) popCodepoint(text);
    if (in.wasPressed(BTN_TRIANGLE)) type(" ");
    if (in.anyPressed({BTN_L2, BTN_L1, BTN_R1})) toggleShift();
    if (in.wasPressed(BTN_R2)) close(true);
    else if (in.wasPressed(BTN_CIRCLE)) close(false);
}

void draw(Canvas& c, Font& keyFont, Font& textFont, Font& smallFont)
{
    if (!isOpen) return;
    const int unit = 112, keyH = 84, gap = 10;
    const int cols = 10;
    int gridW = cols * unit + (cols - 1) * gap;
    int gridH = (int)rows.size() * keyH + ((int)rows.size() - 1) * gap;
    int boxH = 90;
    int panelW = gridW + 80;
    int panelH = 30 + textFont.height + 20 + boxH + 50 + gridH + 24 + smallFont.height + 30;
    int px = (c.w - panelW) / 2, py = (c.h - panelH) / 2;

    c.fillA(0, 0, c.w, c.h, 0x000000, 140);
    c.roundRect((float)px, (float)py, (float)panelW, (float)panelH, 18, 0x11151c, 240);

    // Title and the text typed so far
    textFont.draw(c, px + 40, py + 30, title, 0xffffff, panelW - 80);
    int boxY = py + 30 + textFont.height + 20;
    c.roundRect((float)(px + 40), (float)boxY, (float)gridW, (float)boxH, 14, 0xc0392b);
    c.roundRect((float)(px + 43), (float)(boxY + 3), (float)(gridW - 6), (float)(boxH - 6), 11, 0x1b2029);
    int tx = px + 64, ty = boxY + (boxH - textFont.height) / 2;
    int tw = text.empty() ? 0 : textFont.draw(c, tx, ty, text, 0xffffff, gridW - 60);
    c.fill(tx + tw + 4, boxY + 18, 4, boxH - 36, 0xffffff);  // cursor
    std::string count = std::to_string(codepoints(text)) + "/" + std::to_string(maxLength);
    smallFont.draw(c, px + 40 + gridW - smallFont.width(count) - 10, boxY + boxH + 8, count, 0x9aa0a6);

    // Keys
    int gy = boxY + boxH + 50;
    for (size_t r = 0; r < rows.size(); r++) {
        int x = px + 40;
        int y = gy + (int)r * (keyH + gap);
        for (size_t k = 0; k < rows[r].size(); k++) {
            const Key& key = rows[r][k];
            int w = key.span * unit + (key.span - 1) * gap;
            bool sel = (int)r == row && (int)k == col;
            uint32_t fill = key.special == KEY_OK ? 0x2f6f4e : key.special == KEY_CHAR ? 0x2b313c : 0x3498db;
            if (key.special == KEY_SHIFT && shift == SHIFT_ONCE) fill = 0x2772a4;
            if (key.special == KEY_SHIFT && shift == SHIFT_LOCK) fill = 0xe67e22;
            if (sel) {
                c.roundRect((float)x, (float)y, (float)w, (float)keyH, 12, 0xffffff);
                c.roundRect((float)(x + 4), (float)(y + 4), (float)(w - 8), (float)(keyH - 8), 9, 0xe74c3c);
            } else {
                c.roundRect((float)x, (float)y, (float)w, (float)keyH, 12, fill);
            }
            std::string label = keyLabel(key);
            int lw = keyFont.width(label);
            keyFont.draw(c, x + (w - lw) / 2, y + (keyH - keyFont.height) / 2, label, 0xffffff);
            x += w + gap;
        }
    }

    std::string hint = "Cross: type    Square: delete    Triangle: space    L2: ABC (2x = CAPS)    R2: done    Circle: cancel";
    smallFont.draw(c, (c.w - smallFont.width(hint)) / 2, gy + gridH + 24, hint, 0x9aa0a6);
}

bool poll(bool& accepted, std::string& out)
{
    if (!finished) return false;
    finished = false;
    accepted = wasAccepted;
    out = text;
    return true;
}

}  // namespace TextInput
