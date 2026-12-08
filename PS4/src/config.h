#pragma once
// Settings and translations, mirroring the PC version's configHandler / textHandler / keyManager.
//
// Settings live in config.json and controls.json in a writable folder (/data/StringWalk on the
// console). config.json starts as a copy of the packaged default (assets/config/config.json).
#include <map>
#include <string>
#include <vector>

#include "json.h"

namespace Config {
void init();
Json read(const std::string& key, const Json& def = Json(), const std::string& file = "config.json");
void write(const std::string& key, const Json& value, const std::string& file = "config.json");

// Convenience: config values are stored as strings like the PC version ("60", "1280x720")
std::string readString(const std::string& key, const std::string& def);
std::vector<std::string> readList(const std::string& key);
}  // namespace Config

namespace Text {
void reload();                                     // after the language changed
std::string get(const std::string& key);           // fallback: English, then "Key Name"
// str.format(**args): fills {name} placeholders; returns the template if one is missing
std::string format(const std::string& key, const std::map<std::string, std::string>& args);
std::string formatTemplate(const std::string& tmpl, const std::map<std::string, std::string>& args);

struct Language { std::string code, name; };
std::vector<Language> languages();
}  // namespace Text

// Hotkeys: the four actions of the PC hotkey menu, bound to controller buttons.
namespace Bindings {
extern const char* const ACTIONS[4];  // jump, move_left, move_right, pause
std::map<std::string, std::string> load();
void save(const std::map<std::string, std::string>& bindings);
}  // namespace Bindings
