// StringWalk for PS4: the main window (__main__.py) and all menus (gui/*.py).
//
// Menus are lists of widgets drawn in the style of gui/styles/button.qss and driven with the
// controller like utility/ui/controllerNavigation.py: up/down moves the focus, Cross presses,
// Circle / Options go back.
#include <SDL2/SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <vector>

#include "audio.h"
#include "config.h"
#include "game.h"
#include "gfx.h"
#include "input.h"
#include "lobby.h"
#include "platform.h"
#include "textinput.h"

#ifdef SW_PS4
#include <orbis/SystemService.h>
#endif

// ------------------------------------------------------------------ style (button.qss)

namespace Style {
const uint32_t RED = 0xe74c3c, RED_BORDER = 0xc0392b;
const uint32_t BLUE = 0x3498db, BLUE_BORDER = 0x2772a4;
const uint32_t GREEN = 0x2f6f4e, GREEN_BORDER = 0x214d36;
const uint32_t DISABLED = 0x95a5a6, DISABLED_BORDER = 0x7f8c8d, DISABLED_TEXT = 0xbdc3c7;
const uint32_t PANEL = 0x11151c;  // rgba(17, 21, 28, ...)
const uint32_t WHITE = 0xffffff;
}  // namespace Style

static int S(double v) { return (int)std::lround(v * UI_SCALE); }

struct Fonts {
    Font button, title, info, infoBold, infoItalic, edit;
    void load()
    {
        button.load(assetPath("fonts/NotoSans-Bold.ttf"), S(18));
        title.load(assetPath("fonts/NotoSans-Bold.ttf"), S(26));
        info.load(assetPath("fonts/NotoSans-Regular.ttf"), S(15));
        infoBold.load(assetPath("fonts/NotoSans-Bold.ttf"), S(15));
        infoItalic.load(assetPath("fonts/NotoSans-Italic.ttf"), S(15));
        edit.load(assetPath("fonts/NotoSans-Regular.ttf"), S(16));
    }
};
static Fonts fonts;
static Image soundIcon, muteIcon;

// ------------------------------------------------------------------ widgets

struct Widget {
    enum Kind { BUTTON, DROPDOWN, LINE_EDIT, LABEL } kind = BUTTON;
    std::string text;
    std::string variant;  // "", "setting", "sound", "mute" / "lobbyTitle", "lobbyInfo" / "lobby"
    bool enabled = true;
    bool readOnly = false;
    std::string placeholder;
    std::function<void()> action;        // button pressed / line edit chosen
    std::vector<std::string> options;    // dropdown
    int current = 0;
    std::function<void(int)> onSelect;
    struct Line { std::string text; int style; };  // label lines: 0 normal, 1 bold, 2 italic
    std::vector<Line> lines;
    int row = 0;
    int w = 250, h = 80;  // slot size in PC pixels (addMenuWidget: 250x80)
    // computed screen rectangle of the slot
    int x0 = 0, y0 = 0, sw = 0, sh = 0;

    bool focusable() const
    {
        if (kind == LABEL || !enabled) return false;
        if (kind == LINE_EDIT) return !readOnly;
        return true;
    }
};

class App;

class Menu {
public:
    explicit Menu(App& app) : app(app) {}
    virtual ~Menu() {}
    virtual void build() = 0;               // (re)create the widgets with the current texts
    virtual void escape();                  // Escape / Circle: press the "Back" button
    virtual void update() {}                // every frame while shown
    virtual bool handleCapture(const InputState&) { return false; }  // hotkey menu listening
    virtual void onShow() {}

    void handle(const InputState& in);
    void draw(Canvas& c);

    std::vector<Widget> widgets;
    int backIndex = -1;
    int focused = 0;  // index into widgets
    int popupIndex = -1, popupChoice = 0;  // open dropdown list

protected:
    App& app;
    Widget& add(Widget w)
    {
        widgets.push_back(std::move(w));
        return widgets.back();
    }
    Widget button(const std::string& text, std::function<void()> action, const std::string& variant = "")
    {
        Widget w;
        w.kind = Widget::BUTTON;
        w.text = text;
        w.action = std::move(action);
        w.variant = variant;
        return w;
    }
    void finish();  // lay out the widgets and keep a valid focus (finalizeMenuLayout + autofocus)
    void layout();

private:
    void moveFocus(int step);
    void drawWidget(Canvas& c, const Widget& w, bool focus);
    void drawPopup(Canvas& c);
};

// ------------------------------------------------------------------ the main window

class App {
public:
    bool init();
    void run();

    // MainWindow.navigate(): show a menu, creating it the first time
    void navigate(const std::string& name);
    Menu* menu(const std::string& name);
    void refreshAllMenus();

    bool isPaused() const { return pauseBackground.valid(); }
    void startGame(long long seed);  // seed < 0: single player
    void startGameFromLobby(long long seed);
    void resumeGame();
    void quitToMenu();
    void requestExit() { exitRequested = true; }
    void playVideo() { videoPlaying = true; videoTime = 0; }
    void stopVideo() { videoPlaying = false; }
    void drawBackground(Canvas& c);

    std::unique_ptr<Game> game;
    bool menuVisible = true;
    std::map<std::string, std::string> bindings;
    InputState lastInput;

private:
    SDL_Window* window = nullptr;
    SDL_Surface* surface = nullptr;
    Canvas canvas;
    std::map<std::string, std::unique_ptr<Menu>> menus;
    Menu* currentMenu = nullptr;
    Snapshot pauseBackground;
    bool exitRequested = false;

    std::vector<uint8_t> video;
    int vidW = 0, vidH = 0, vidFps = 15, vidFrames = 0;
    bool videoPlaying = false;
    double videoTime = 0;

    long long pendingLobbySeed = -1;

    void loadVideo();
    void pauseGame();
    void shutdownGame();
    void viewSize(int& w, int& h);
    void draw();
};

// ------------------------------------------------------------------ menu behaviour

void Menu::escape()
{
    if (backIndex >= 0 && backIndex < (int)widgets.size() && widgets[backIndex].action)
        widgets[backIndex].action();
}

void Menu::finish()
{
    if (focused >= (int)widgets.size() || !widgets[(size_t)focused].focusable()) {
        focused = -1;
        for (size_t i = 0; i < widgets.size(); i++)
            if (widgets[i].focusable()) { focused = (int)i; break; }
    }
    popupIndex = -1;
    layout();
}

void Menu::layout()
{
    // Rows stacked vertically with 20 px spacing, each row centred; the block is centred on screen
    const int spacing = 20;
    std::vector<int> rowH, rowW;
    for (auto& w : widgets) {
        if (w.row >= (int)rowH.size()) { rowH.resize((size_t)w.row + 1, 0); rowW.resize((size_t)w.row + 1, 0); }
        rowH[(size_t)w.row] = std::max(rowH[(size_t)w.row], w.h);
        rowW[(size_t)w.row] += (rowW[(size_t)w.row] ? spacing : 0) + w.w;
    }
    int total = 0;
    for (size_t r = 0; r < rowH.size(); r++) total += rowH[r] + (r ? spacing : 0);
    int y = (SCREEN_H - S(total)) / 2;
    std::vector<int> rowX(rowW.size()), rowY(rowH.size());
    int acc = 0;
    for (size_t r = 0; r < rowH.size(); r++) {
        rowY[r] = y + S(acc);
        acc += rowH[r] + spacing;
        rowX[r] = (SCREEN_W - S(rowW[r])) / 2;
    }
    std::vector<int> cursor(rowW.size(), 0);
    for (auto& w : widgets) {
        size_t r = (size_t)w.row;
        w.x0 = rowX[r] + S(cursor[r]);
        w.y0 = rowY[r];
        w.sw = S(w.w);
        w.sh = S(w.h);
        cursor[r] += w.w + spacing;
    }
}

void Menu::moveFocus(int step)
{
    // _move_focus over the focusable widgets (top to bottom, left to right), wrapping around
    std::vector<int> order;
    for (size_t i = 0; i < widgets.size(); i++)
        if (widgets[i].focusable()) order.push_back((int)i);
    if (order.empty()) return;
    auto it = std::find(order.begin(), order.end(), focused);
    if (it == order.end()) { focused = order[0]; return; }
    int idx = (int)(it - order.begin());
    focused = order[(size_t)((idx + step + (int)order.size()) % (int)order.size())];
}

void Menu::handle(const InputState& in)
{
    if (handleCapture(in)) return;

    bool up = in.anyPressed({BTN_UP, BTN_STICK_UP});
    bool down = in.anyPressed({BTN_DOWN, BTN_STICK_DOWN});
    bool left = in.anyPressed({BTN_LEFT, BTN_STICK_LEFT});
    bool right = in.anyPressed({BTN_RIGHT, BTN_STICK_RIGHT});
    bool confirm = in.wasPressed(BTN_CROSS);
    bool back = in.anyPressed({BTN_CIRCLE, BTN_OPTIONS});

    // An open dropdown list takes the input first
    if (popupIndex >= 0) {
        Widget& dd = widgets[(size_t)popupIndex];
        int n = (int)dd.options.size();
        if (up && n) popupChoice = (popupChoice - 1 + n) % n;
        if (down && n) popupChoice = (popupChoice + 1) % n;
        if (confirm) {
            popupIndex = -1;
            if (popupChoice != dd.current) {
                dd.current = popupChoice;
                dd.text = dd.options[(size_t)popupChoice];
                if (dd.onSelect) dd.onSelect(popupChoice);
            }
        } else if (back) {
            popupIndex = -1;
        }
        return;
    }

    if (up || left) moveFocus(-1);
    else if (down || right) moveFocus(1);
    else if (confirm) {
        if (focused < 0) { moveFocus(0); return; }  // nothing selected yet: select the first item
        Widget& w = widgets[(size_t)focused];
        if (w.kind == Widget::DROPDOWN) {
            popupIndex = focused;
            popupChoice = w.current;
        } else if (w.action) {
            if (w.kind == Widget::BUTTON) Audio::playClick();  // button_click (QPushButton press)
            std::function<void()> action = w.action;  // the action may rebuild the widgets
            action();
        }
    } else if (back) {
        escape();
    }
}

static void drawBox(Canvas& c, int x, int y, int w, int h, int radius, int border, uint32_t borderColor,
                    uint32_t fill, int alpha = 255)
{
    c.roundRect((float)x, (float)y, (float)w, (float)h, (float)radius, borderColor, alpha);
    c.roundRect((float)(x + border), (float)(y + border), (float)(w - 2 * border), (float)(h - 2 * border),
                (float)std::max(0, radius - border), fill, alpha);
}

static void centerText(Canvas& c, Font& f, int x, int y, int w, int h, const std::string& s, uint32_t color)
{
    int maxW = w - S(8);
    int tw = std::min(f.width(s), maxW);
    f.draw(c, x + (w - tw) / 2, y + (h - f.height) / 2, s, color, maxW);
}

void Menu::drawWidget(Canvas& c, const Widget& w, bool focus)
{
    using namespace Style;
    int focusBorder = S(3), border = S(2);
    switch (w.kind) {
    case Widget::BUTTON:
    case Widget::DROPDOWN: {
        bool sound = w.variant == "sound" || w.variant == "mute";
        // margin-bottom: 20px -> the visible box is the top 60 px of the 80 px slot
        int bw = sound ? S(60) : w.sw;
        int bh = sound ? S(60) : w.sh - S(20);
        int bx = w.x0 + (w.sw - bw) / 2, by = w.y0;
        uint32_t fill = sound ? GREEN : (w.variant == "setting" ? BLUE : RED);
        uint32_t edge = sound ? GREEN_BORDER : (w.variant == "setting" ? BLUE_BORDER : RED_BORDER);
        uint32_t textColor = WHITE;
        if (!w.enabled) { fill = DISABLED; edge = DISABLED_BORDER; textColor = DISABLED_TEXT; }
        int b = border;
        if (focus) { edge = WHITE; b = focusBorder; }
        drawBox(c, bx, by, bw, bh, sound ? S(12) : S(10), b, edge, fill);
        if (sound) {
            const Image& icon = w.variant == "mute" ? muteIcon : soundIcon;
            c.blitRect(icon, 0, 0, icon.w, icon.h, bx + (bw - icon.w) / 2, by + (bh - icon.h) / 2,
                       bx + (bw - icon.w) / 2 + icon.w, by + (bh - icon.h) / 2 + icon.h);
        } else if (w.kind == Widget::DROPDOWN) {
            centerText(c, fonts.button, bx, by, bw - S(30), bh, w.text, textColor);
            // drop-down arrow
            int ax = bx + bw - S(30), ay = by + bh / 2 - S(3);
            for (int i = 0; i < S(6); i++) c.fill(ax + i, ay + i, S(12) - 2 * i, 1, textColor);
        } else {
            centerText(c, fonts.button, bx, by, bw, bh, w.text, textColor);
        }
        break;
    }
    case Widget::LINE_EDIT: {
        uint32_t edge = w.readOnly ? DISABLED_BORDER : (focus ? WHITE : RED_BORDER);
        drawBox(c, w.x0, w.y0, w.sw, w.sh, S(10), border, edge, PANEL, 210);
        if (w.text.empty())
            centerText(c, fonts.edit, w.x0, w.y0, w.sw, w.sh, w.placeholder, 0x7f8287);
        else
            centerText(c, fonts.edit, w.x0, w.y0, w.sw, w.sh, w.text, w.readOnly ? DISABLED_TEXT : WHITE);
        break;
    }
    case Widget::LABEL: {
        if (w.variant == "lobbyTitle") {
            c.roundRect((float)w.x0, (float)w.y0, (float)w.sw, (float)w.sh, (float)S(10), PANEL, 190);
            centerText(c, fonts.title, w.x0, w.y0, w.sw, w.sh, w.text, WHITE);
        } else {
            c.roundRect((float)w.x0, (float)w.y0, (float)w.sw, (float)w.sh, (float)S(10), PANEL, 210);
            int y = w.y0 + S(10);
            for (auto& line : w.lines) {
                Font& f = line.style == 1 ? fonts.infoBold : line.style == 2 ? fonts.infoItalic : fonts.info;
                for (auto& part : f.wrap(line.text, w.sw - S(28))) {
                    f.draw(c, w.x0 + S(14), y, part, WHITE);
                    y += f.height;
                }
            }
        }
        break;
    }
    }
}

void Menu::drawPopup(Canvas& c)
{
    if (popupIndex < 0) return;
    const Widget& dd = widgets[(size_t)popupIndex];
    int itemH = S(36);
    int x = dd.x0, y = dd.y0 + dd.sh - S(20);
    int h = itemH * (int)dd.options.size();
    if (y + h > SCREEN_H) y = std::max(0, dd.y0 - h);
    c.fillA(x, y, dd.sw, h, Style::PANEL, 240);
    for (size_t i = 0; i < dd.options.size(); i++) {
        int iy = y + (int)i * itemH;
        if ((int)i == popupChoice) c.fill(x, iy, dd.sw, itemH, Style::BLUE);
        centerText(c, fonts.button, x, iy, dd.sw, itemH, dd.options[i], Style::WHITE);
    }
}

void Menu::draw(Canvas& c)
{
    for (size_t i = 0; i < widgets.size(); i++) drawWidget(c, widgets[i], (int)i == focused && popupIndex < 0);
    drawPopup(c);
}

// ------------------------------------------------------------------ main menu (gui/mainMenu.py)

class MainMenu : public Menu {
public:
    explicit MainMenu(App& app) : Menu(app) { Audio::playMusic(); }

    void build() override
    {
        widgets.clear();
        int row = 0;
        auto addRow = [&](Widget w) { w.row = row++; add(std::move(w)); };
        if (app.isPaused()) {
            addRow(button(Text::get("resume"), [this] { resumeGame(); }));
            addRow(button(Text::get("quit_to_menu"), [this] { app.quitToMenu(); }));
        } else {
            addRow(button(Text::get("start"), [this] { app.startGame(-1); }));
            addRow(button(Text::get("start_multiplayer"), [this] { app.navigate("lobby"); }));
        }
        addRow(button(Text::get("settings"), [this] { app.navigate("settings"); }));
        addRow(button(Text::get("exit"), [this] { app.requestExit(); }));
        Widget sound = button("", [this] { toggleMute(); }, Audio::musicMuted() ? "mute" : "sound");
        addRow(sound);
        finish();
    }

    void escape() override { resumeGame(); }

private:
    void resumeGame()
    {
        if (!app.game) return;
        app.resumeGame();
    }
    void toggleMute()
    {
        Audio::toggleMusic();
        for (auto& w : widgets)
            if (w.variant == "sound" || w.variant == "mute") w.variant = Audio::musicMuted() ? "mute" : "sound";
    }
};

// ------------------------------------------------------------------ settings (gui/settingsMenu.py)

class SettingsMenu : public Menu {
public:
    using Menu::Menu;
    void build() override
    {
        widgets.clear();
        const char* keys[] = {"language", "resolution", "fps", "hotkeys", "back"};
        const char* targets[] = {"lang", "resolution", "fps", "hotkeys", "main"};
        for (int i = 0; i < 5; i++) {
            std::string target = targets[i];
            Widget w = button(Text::get(keys[i]), [this, target] { app.navigate(target); });
            w.row = i;
            add(std::move(w));
        }
        backIndex = 4;
        finish();
    }
};

// ------------------------------------------------------------------ language (gui/settings/langSelect.py)

class LangMenu : public Menu {
public:
    using Menu::Menu;
    void build() override
    {
        widgets.clear();
        int row = 0;
        for (auto& lang : Text::languages()) {
            std::string code = lang.code;
            Widget w = button(lang.name, [this, code] {
                Config::write("lang", Json::string(code));
                Text::reload();
                app.refreshAllMenus();
            }, "setting");
            w.row = row++;
            add(std::move(w));
        }
        Widget back = button(Text::get("back"), [this] { app.navigate("settings"); });
        back.row = row;
        add(std::move(back));
        backIndex = (int)widgets.size() - 1;
        finish();
    }
};

// ------------------------------------------------------------------ resolution / FPS dropdowns

class ChoiceMenu : public Menu {
public:
    ChoiceMenu(App& app, std::string listKey, std::string currentKey, std::string fallback)
        : Menu(app), listKey(std::move(listKey)), currentKey(std::move(currentKey)), fallback(std::move(fallback)) {}

    void build() override
    {
        widgets.clear();
        Widget dd;
        dd.kind = Widget::DROPDOWN;
        dd.variant = "setting";
        dd.options = Config::readList(listKey);
        if (dd.options.empty()) dd.options.push_back(fallback);
        std::string current = Config::readString(currentKey, fallback);
        auto it = std::find(dd.options.begin(), dd.options.end(), current);
        dd.current = it == dd.options.end() ? 0 : (int)(it - dd.options.begin());
        dd.text = it == dd.options.end() ? current : *it;
        std::vector<std::string> options = dd.options;
        std::string key = currentKey;
        dd.onSelect = [options, key](int i) { Config::write(key, Json::string(options[(size_t)i])); };
        dd.row = 0;
        add(std::move(dd));
        Widget back = button(Text::get("back"), [this] { app.navigate("settings"); });
        back.row = 1;
        add(std::move(back));
        backIndex = 1;
        finish();
    }

private:
    std::string listKey, currentKey, fallback;
};

// ------------------------------------------------------------------ hotkeys (gui/hotkeyMenu.py)

class HotkeyMenu : public Menu {
public:
    explicit HotkeyMenu(App& app) : Menu(app) { bindings = Bindings::load(); }

    void build() override
    {
        widgets.clear();
        int row = 0;
        for (const char* action : Bindings::ACTIONS) {
            std::string a = action;
            Widget w = button(labelFor(a), [this, a] { startCapture(a); });
            w.w = 340;  // plain QPushButtons, wider than the 250 px menu buttons
            w.row = row++;
            add(std::move(w));
        }
        Widget back = button(Text::get("back"), [this] { app.navigate("settings"); });
        back.w = 340;
        back.row = row;
        add(std::move(back));
        backIndex = (int)widgets.size() - 1;
        finish();
    }

    bool handleCapture(const InputState& in) override
    {
        if (listening.empty()) return false;
        // The next button pressed becomes the binding (any button, like any key on PC)
        for (int b = 0; b < BTN_COUNT; b++) {
            if (!in.wasPressed(b)) continue;
            bindings[listening] = buttonName(b);
            Bindings::save(bindings);
            app.bindings = bindings;
            listening.clear();
            build();
            return true;
        }
        return true;
    }

private:
    std::map<std::string, std::string> bindings;
    std::string listening;

    std::string labelFor(const std::string& action)
    {
        std::string label = Text::get(action) + ": ";
        if (action == listening) return label + "... (" + Text::get("hotkey_press_key") + ")";
        return label + bindings[action];
    }
    void startCapture(const std::string& action)
    {
        listening = action;
        for (size_t i = 0; i < 4; i++) widgets[i].text = labelFor(Bindings::ACTIONS[i]);
    }
};

// ------------------------------------------------------------------ lobby (gui/lobbyMenu.py)

class LobbyMenu : public Menu {
public:
    explicit LobbyMenu(App& app) : Menu(app)
    {
        std::string saved = Config::readString("username", "");
        if (!saved.empty()) {
            lobby.username = cleanName(saved);
            nameText = lobby.username;
        }
    }

    void build() override
    {
        widgets.clear();
        // Title
        Widget title;
        title.kind = Widget::LABEL;
        title.variant = "lobbyTitle";
        title.text = Text::get("lobby_title");
        title.w = PANEL_WIDTH;
        title.h = 48;
        title.row = 0;
        add(title);
        // Name and host IP side by side
        Widget name;
        name.kind = Widget::LINE_EDIT;
        name.variant = "lobby";
        name.placeholder = Text::get("username");
        name.w = 250;
        name.h = 48;
        name.row = 1;
        name.action = [this] { editName(); };
        add(name);
        Widget ip = name;
        ip.placeholder = Text::get("lobby_ip") + " 192.168.1.10";
        ip.action = [this] { editIp(); };
        add(ip);
        Widget create = button(Text::get("create_lobby"), [this] { createLobby(); });
        create.row = 2;
        add(create);
        Widget join = button(Text::get("join_lobby"), [this] { joinLobby(); });
        join.row = 2;
        add(join);
        Widget info;
        info.kind = Widget::LABEL;
        info.variant = "lobbyInfo";
        info.w = PANEL_WIDTH;
        info.h = 96;
        info.row = 3;
        add(info);
        Widget start = button(Text::get("start"), [] { lobby.startGame(); });
        start.row = 4;
        add(start);
        Widget back = button(Text::get("back"), [this] { goBack(); });
        back.row = 4;
        add(back);
        backIndex = 7;
        applyState();
        finish();
    }

    void update() override
    {
        // Join finished (it runs in the background, like the awaited join_lobby)
        if (joining && lobby.joinFinished) {
            joining = false;
            if (lobby.joinError.empty()) {
                errorKey.clear();
            } else {
                errorKey = lobby.joinError;
                errorArgs = {{"host", lobby.joinHost}, {"reason", lobby.joinErrorReason}};
            }
        }
        // Text typed on the system keyboard
        bool accepted = false;
        std::string text;
        if (editing >= 0 && TextInput::poll(accepted, text)) {
            int field = editing;
            editing = -1;
            if (accepted) {
                if (field == 0) {
                    nameText = text;
                    saveUsername();
                } else {
                    ipText = text;
                    joinLobby();  // returnPressed -> join
                }
            }
        }
        int focusedBefore = focused;
        applyState();
        if (focusedBefore >= 0 && focusedBefore < (int)widgets.size() && !widgets[(size_t)focusedBefore].focusable())
            finish();
        else
            layout();
    }

private:
    static const int PANEL_WIDTH = 250 * 2 + 20;  // two buttons side by side
    std::string nameText, ipText;
    std::string errorKey;  // local message shown instead of the lobby status
    std::map<std::string, std::string> errorArgs;
    bool joining = false;
    int editing = -1;  // 0 name, 1 ip

    std::string enteredName() { return cleanName(nameText, Text::get("default_player_name")); }

    void saveUsername()
    {
        std::string name = enteredName();
        lobby.username = name;
        bool blank = cleanName(nameText, "").empty();
        if (!blank) {
            nameText = name;
            Config::write("username", Json::string(name));
        }
    }

    void editName()
    {
        if (TextInput::open(TextInput::NAME, Text::get("username"), nameText, MAX_NAME_LENGTH)) editing = 0;
    }
    void editIp()
    {
        if (TextInput::open(TextInput::ADDRESS, Text::get("lobby_ip"), ipText, 64)) editing = 1;
    }

    void createLobby()
    {
        errorKey.clear();
        saveUsername();
        std::string err = lobby.hostLobby(lobby.username);
        if (!err.empty()) {
            errorKey = "error_create_failed";
            errorArgs = {{"reason", err}};
        }
    }

    void joinLobby()
    {
        if (lobby.inLobby() || joining) return;
        std::string host = ipText;
        host.erase(0, host.find_first_not_of(" \t"));
        host.erase(host.find_last_not_of(" \t") + 1);
        errorKey.clear();
        if (host.empty()) {
            errorKey = "error_enter_ip";
            errorArgs = {{"port", std::to_string(LOBBY_PORT)}};
            return;
        }
        errorKey = "status_connecting";
        errorArgs = {{"host", host}};
        saveUsername();
        joining = true;
        lobby.joinLobby(host, lobby.username);
    }

    void goBack()
    {
        lobby.closeLobby();
        joining = false;
        errorKey.clear();
        app.navigate("main");
    }

    std::string t(const std::string& key, const std::map<std::string, std::string>& args = {})
    {
        return Text::format(key, args);
    }

    void applyState()
    {
        if (widgets.size() < 8) return;
        bool inLobby = lobby.inLobby();
        bool isHost = lobby.isHost;

        Widget& info = widgets[5];
        info.lines.clear();
        std::string statusKey = errorKey.empty() ? lobby.status : errorKey;
        auto statusArgs = errorKey.empty() ? lobby.statusArgs : errorArgs;
        info.lines.push_back({t(statusKey, statusArgs), 1});
        if (inLobby && !lobby.roster.empty()) {
            info.lines.push_back({t("lobby_players", {{"count", std::to_string(lobby.playerCount())},
                                                      {"max", std::to_string(MAX_PLAYERS)}}), 0});
            for (auto& p : lobby.roster) {
                std::vector<std::string> tags;
                if (p.id == "p1") tags.push_back(t("lobby_tag_host"));
                if (p.id == lobby.localId) tags.push_back(t("lobby_tag_you"));
                std::string suffix;
                for (size_t i = 0; i < tags.size(); i++) suffix += (i ? ", " : "") + tags[i];
                info.lines.push_back({"    \xe2\x80\xa2 " + p.name + (suffix.empty() ? "" : " (" + suffix + ")"), 0});
            }
        }
        if (inLobby && isHost && !lobby.peerConnected()) info.lines.push_back({t("player_two_waiting"), 2});
        if (!inLobby && errorKey.empty()) info.lines.push_back({t("lobby_hint"), 0});
        // Height grows with the text (setMinimumHeight(96) + word wrap)
        int lineCount = 0;
        for (auto& line : info.lines) {
            Font& f = line.style == 1 ? fonts.infoBold : line.style == 2 ? fonts.infoItalic : fonts.info;
            lineCount += (int)f.wrap(line.text, S(PANEL_WIDTH) - S(28)).size();
        }
        info.h = std::max(96, (int)std::ceil((lineCount * fonts.info.height + S(20)) / UI_SCALE));

        if (isHost && !lobby.hostAddress.empty()) ipText = lobby.hostAddress;
        Widget& name = widgets[1];
        Widget& ip = widgets[2];
        name.text = nameText.empty() && lobby.username != "Player" ? lobby.username : nameText;
        ip.text = ipText;
        name.readOnly = inLobby;  // names are sent when joining
        ip.readOnly = inLobby;
        widgets[3].enabled = !inLobby;  // create
        widgets[4].enabled = !inLobby;  // join
        widgets[6].enabled = isHost && lobby.peerConnected();  // only the host starts, once someone joined
    }
};

// ------------------------------------------------------------------ App

Menu* App::menu(const std::string& name)
{
    auto it = menus.find(name);
    if (it != menus.end()) return it->second.get();
    std::unique_ptr<Menu> m;
    if (name == "main") m = std::make_unique<MainMenu>(*this);
    else if (name == "settings") m = std::make_unique<SettingsMenu>(*this);
    else if (name == "lang") m = std::make_unique<LangMenu>(*this);
    else if (name == "resolution") m = std::make_unique<ChoiceMenu>(*this, "resolutions", "current_resolution", "1280x720");
    else if (name == "fps") m = std::make_unique<ChoiceMenu>(*this, "framerates", "current_fps", "60");
    else if (name == "hotkeys") m = std::make_unique<HotkeyMenu>(*this);
    else if (name == "lobby") m = std::make_unique<LobbyMenu>(*this);
    else return nullptr;
    m->build();
    Menu* raw = m.get();
    menus[name] = std::move(m);
    return raw;
}

void App::navigate(const std::string& name)
{
    Menu* m = menu(name);
    if (!m) return;
    currentMenu = m;
    m->onShow();
}

void App::refreshAllMenus()
{
    for (auto& kv : menus) kv.second->build();
}

void App::viewSize(int& w, int& h)
{
    std::string res = Config::readString("current_resolution", "1280x720");
    w = 1280;
    h = 720;
    size_t x = res.find('x');
    if (x != std::string::npos) {
        int rw = atoi(res.substr(0, x).c_str()), rh = atoi(res.substr(x + 1).c_str());
        if (rw >= 320 && rh >= 240) { w = rw; h = rh; }
    }
}

void App::shutdownGame()
{
    if (!game) return;
    // Let the other players know we left so our character disappears for them
    Json leave = Json::object();
    leave.set("type", Json::string("leave"));
    lobby.send(leave);
    game.reset();
}

void App::startGame(long long seed)
{
    shutdownGame();  // a previous (paused) game would keep running its network updates
    pauseBackground.clear();
    stopVideo();
    menuVisible = false;
    Audio::stopMusic();  // stop the menu music when entering the game
    int w, h;
    viewSize(w, h);
    int fps = atoi(Config::readString("current_fps", "60").c_str());
    bool debug = Config::read("debug_mode", Json::boolean(false)).b;
    game = std::make_unique<Game>(seed, w, h, fps, debug, bindings);
    menu("main")->build();
}

void App::startGameFromLobby(long long seed)
{
    // Start through the main menu so pausing returns to it with a "resume" option
    navigate("main");
    startGame(seed);
}

void App::pauseGame()
{
    if (!game || game->isPaused) return;
    game->pause();
    // Capture the game frame, blurred (blur_pixmap radius 15), as the menu background
    if (canvas.begin(surface)) {
        game->draw(canvas);
        pauseBackground.capture(canvas, 7);
        canvas.end();
    }
    menuVisible = true;
    navigate("main");
    Audio::playMusic();  // resume_game stops it again
    menu("main")->build();
}

void App::resumeGame()
{
    if (!game) return;
    menuVisible = false;
    Audio::stopMusic();
    int w, h;
    viewSize(w, h);
    game->setView(w, h);
    game->resume(lastInput, bindings, atoi(Config::readString("current_fps", "60").c_str()));
}

void App::quitToMenu()
{
    shutdownGame();
    pauseBackground.clear();
    playVideo();  // bring back the menu background video and music
    Audio::playMusic();
    menu("main")->build();
    // Still connected to a lobby: go back there so another round can be started
    if (lobby.inLobby()) navigate("lobby");
}

void App::loadVideo()
{
    FILE* f = fopen(assetPath("video/lobby.vid").c_str(), "rb");
    if (!f) { logf("Video background unavailable"); return; }
    uint32_t hdr[4];
    if (fread(hdr, 4, 4, f) == 4 && hdr[0] && hdr[1] && hdr[0] <= 4096 && hdr[1] <= 4096) {
        vidW = (int)hdr[0];
        vidH = (int)hdr[1];
        vidFps = hdr[2] ? (int)hdr[2] : 15;
        size_t frameSize = (size_t)vidW * vidH * 2;
        video.resize(frameSize * hdr[3]);
        size_t got = fread(video.data(), 1, video.size(), f);
        vidFrames = (int)(got / frameSize);
        video.resize(frameSize * (size_t)vidFrames);
    }
    fclose(f);
}

void App::drawBackground(Canvas& c)
{
    if (pauseBackground.valid()) {
        pauseBackground.draw(c);
    } else if (videoPlaying && vidFrames > 0) {
        size_t frame = (size_t)(videoTime * vidFps) % (size_t)vidFrames;
        c.videoFrame(video.data() + frame * (size_t)vidW * vidH * 2, vidW, vidH, 0, 0, (float)SCREEN_W / vidW);
    } else {
        c.fill(0, 0, c.w, c.h, Style::PANEL);  // background-color: #11151c
    }
}

bool App::init()
{
    platformInit();
    if (SDL_Init(SDL_INIT_VIDEO) != 0) {
        logf("SDL_Init failed: %s", SDL_GetError());
        return false;
    }
    fontInit();
    window = SDL_CreateWindow("StringWalk", SDL_WINDOWPOS_UNDEFINED, SDL_WINDOWPOS_UNDEFINED, SCREEN_W, SCREEN_H, 0);
    if (!window) { logf("SDL_CreateWindow failed: %s", SDL_GetError()); return false; }
    surface = SDL_GetWindowSurface(window);
    if (!surface || !canvas.begin(surface)) { logf("No 32-bit window surface"); return false; }
    canvas.end();

    Config::init();
    Text::reload();
    bindings = Bindings::load();
    fonts.load();
    soundIcon.load(assetPath("icons/sound.rgba"));
    muteIcon.load(assetPath("icons/mute.rgba"));
    loadVideo();
    inputInit();
    Audio::start();

    lobby.onStart = [this](long long seed) { pendingLobbySeed = seed; };
    playVideo();
    navigate("main");
    draw();  // have a first frame ready before the splash screen goes away
#ifdef SW_PS4
    // The console keeps showing the app's loading picture until the app hides it
    int rc = sceSystemServiceHideSplashScreen();
    if (rc < 0) logf("sceSystemServiceHideSplashScreen failed: 0x%08x", (unsigned)rc);
#endif
    return true;
}

void App::draw()
{
    if (!canvas.begin(surface)) return;
    if (game && !menuVisible) {
        game->draw(canvas);
    } else {
        drawBackground(canvas);
        if (currentMenu) currentMenu->draw(canvas);
        TextInput::draw(canvas, fonts.button, fonts.title, fonts.info);
    }
    canvas.end();
    SDL_UpdateWindowSurface(window);
}

void App::run()
{
    // Desktop test hooks: SW_SCRIPT="frame:Button,frame:Button,..." presses buttons on given frames,
    // SW_SHOTS="frame:file.bmp,..." saves screenshots, SW_FRAMES=n quits after n frames.
    std::map<int, uint32_t> script;
    std::map<int, std::string> shots;
    int maxFrames = 0;
#ifndef SW_PS4
    auto parse = [](const char* env, auto fn) {
        if (!env) return;
        std::string s = env;
        size_t p = 0;
        while (p < s.size()) {
            size_t e = s.find(',', p);
            if (e == std::string::npos) e = s.size();
            std::string item = s.substr(p, e - p);
            size_t colon = item.find(':');
            if (colon != std::string::npos) fn(atoi(item.substr(0, colon).c_str()), item.substr(colon + 1));
            p = e + 1;
        }
    };
    parse(getenv("SW_SCRIPT"), [&](int f, const std::string& b) {
        int btn = buttonFromName(b);
        if (btn >= 0) script[f] |= 1u << btn;
    });
    parse(getenv("SW_SHOTS"), [&](int f, const std::string& file) { shots[f] = file; });
    if (getenv("SW_FRAMES")) maxFrames = atoi(getenv("SW_FRAMES"));
#endif

    uint64_t last = nowMicros();
    for (int frame = 0; !exitRequested; frame++) {
        uint64_t frameStart = nowMicros();
        double dt = (double)(frameStart - last) / 1e6;
        last = frameStart;
        if (videoPlaying) videoTime += std::min(dt, 0.1);

        auto sc = script.find(frame);
        inputInject(sc != script.end() ? sc->second : 0);
        InputState in = inputPoll();
        if (in.quit) break;
        if (TextInput::active()) {  // the on-screen keyboard has the controller
            TextInput::handle(in);
            in = InputState();
        }
        lastInput = in;

        if (game && !menuVisible) {
            if (game->pausePressed(in)) pauseGame();
        } else if (currentMenu) {
            currentMenu->handle(in);
        }

        lobby.poll();
        if (pendingLobbySeed >= 0) {
            long long seed = pendingLobbySeed;
            pendingLobbySeed = -1;
            startGameFromLobby(seed);
        }
        if (menuVisible && currentMenu) currentMenu->update();

        if (game) {
            if (!menuVisible) game->tick(in);
            game->sendPosition();  // network_loop keeps sending while paused, too
        }

        draw();

        auto shot = shots.find(frame);
        if (shot != shots.end()) SDL_SaveBMP(surface, shot->second.c_str());
        if (maxFrames && frame + 1 >= maxFrames) break;

        // Frame pacing: the game's FPS setting while playing, 60 in the menus
        int fps = (game && !menuVisible) ? game->targetFps : 60;
        uint64_t frameUs = 1000000ull / (uint64_t)std::max(5, fps);
        uint64_t spent = nowMicros() - frameStart;
        if (spent < frameUs) sleepMicros(frameUs - spent);
    }

    lobby.closeLobby();
    game.reset();
    Audio::stop();
    SDL_DestroyWindow(window);
    SDL_Quit();
}

int main(int, char**)
{
    App app;
    if (!app.init()) {
#ifdef SW_PS4
        for (;;) sleepMicros(1000000);  // keep the error log readable instead of crashing out
#endif
        return 1;
    }
    app.run();
#ifdef SW_PS4
    sceSystemServiceLoadExec("exit", nullptr);  // close the app properly and return to the home screen
#endif
    return 0;
}
