#pragma once
// Text entry for the lobby's name and IP fields: an on-screen keyboard drawn by the game.
// (The PS4 system keyboard, sceImeDialog, cancels itself as soon as a key is pressed when
// opened from this app, so the game brings its own.)
//
// Controls: D-pad / stick move, Cross types the selected key, Square deletes, Triangle adds a
// space, L2 shifts (twice = caps lock), R2 confirms, Circle cancels.
#include <string>

#include "gfx.h"
#include "input.h"

namespace TextInput {
enum Kind { NAME, ADDRESS };
// Opens the keyboard with `current` as the starting text
bool open(Kind kind, const std::string& title, const std::string& current, int maxLength);
bool active();
void handle(const InputState& in);  // call every frame while active()
void draw(Canvas& c, Font& keyFont, Font& textFont, Font& smallFont);
// Returns true once the keyboard closed; `accepted` tells whether the player confirmed
bool poll(bool& accepted, std::string& text);
}
