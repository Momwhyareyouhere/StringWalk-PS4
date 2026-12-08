#include "config.h"

#include <sys/stat.h>

#include <algorithm>
#include <cctype>

#include "platform.h"

namespace {
std::string configDir;  // empty: nothing can be saved, settings only last until the game closes
std::map<std::string, Json> files;  // file name -> contents (cached; the game is the only writer)

bool tryDir(const std::string& dir)
{
    mkdir(dir.c_str(), 0777);
    std::string probe = dir + "/.write_test";
    if (!writeFile(probe, "ok")) return false;
    remove(probe.c_str());
    configDir = dir;
    return true;
}

std::string pathOf(const std::string& file) { return configDir + "/" + file; }

Json& fileData(const std::string& file)
{
    auto it = files.find(file);
    if (it != files.end()) return it->second;
    Json data;
    if (!configDir.empty()) data = loadJsonFile(pathOf(file));
    if (!data.isObject() && file == "config.json") {
        // Bootstrap: first start uses the packaged defaults
        data = loadJsonFile(assetPath("config/config.json"));
        if (!data.isObject()) data = Json::object();
        if (!configDir.empty()) writeFile(pathOf(file), data.dump(4));
    }
    if (!data.isObject()) data = Json::object();
    return files[file] = data;
}

Json langData;
Json englishData;
}  // namespace

namespace Config {

void init()
{
#ifdef SW_PS4
    if (!tryDir("/data/StringWalk") && !tryDir("/download0/StringWalk"))
        logf("No writable folder for settings: they won't be saved");
#else
    const char* home = getenv("HOME");
    std::string base = std::string(home ? home : ".") + "/.config";
    mkdir(base.c_str(), 0777);
    if (!tryDir(base + "/StringWalk-PS4")) tryDir(".");
#endif
    if (!configDir.empty()) logf("Settings folder: %s", configDir.c_str());
}

Json read(const std::string& key, const Json& def, const std::string& file)
{
    const Json* v = fileData(file).get(key);
    return (v && !v->isNull()) ? *v : def;
}

void write(const std::string& key, const Json& value, const std::string& file)
{
    Json& data = fileData(file);
    data.set(key, value);
    if (!configDir.empty() && !writeFile(pathOf(file), data.dump(4)))
        logf("Could not save %s", file.c_str());
}

std::string readString(const std::string& key, const std::string& def)
{
    Json v = read(key);
    if (v.isNull()) return def;
    return v.toText();
}

std::vector<std::string> readList(const std::string& key)
{
    std::vector<std::string> out;
    Json v = read(key);
    for (auto& item : v.arr) out.push_back(item.toText());
    return out;
}

}  // namespace Config

namespace Text {

void reload()
{
    englishData = loadJsonFile(assetPath("i18n/en.json"));
    std::string lang = Config::readString("lang", "en");
    langData = lang == "en" ? englishData : loadJsonFile(assetPath("i18n/" + lang + ".json"));
}

std::string get(const std::string& key)
{
    if (englishData.isNull()) reload();
    const Json* v = langData.get(key);
    if (!v || !v->isString()) v = englishData.get(key);
    if (v && v->isString()) return v->str;
    // Like key.replace("_", " ").title()
    std::string out = key;
    bool start = true;
    for (char& c : out) {
        if (c == '_') c = ' ';
        if (isalpha((unsigned char)c)) {
            c = start ? (char)toupper((unsigned char)c) : (char)tolower((unsigned char)c);
            start = false;
        } else {
            start = true;
        }
    }
    return out;
}

std::string formatTemplate(const std::string& tmpl, const std::map<std::string, std::string>& args)
{
    std::string out;
    size_t i = 0;
    while (i < tmpl.size()) {
        if (tmpl[i] == '{') {
            if (i + 1 < tmpl.size() && tmpl[i + 1] == '{') { out += '{'; i += 2; continue; }
            size_t end = tmpl.find('}', i);
            if (end == std::string::npos) return tmpl;
            auto it = args.find(tmpl.substr(i + 1, end - i - 1));
            if (it == args.end()) return tmpl;  // KeyError: the PC version shows the raw template
            out += it->second;
            i = end + 1;
        } else if (tmpl[i] == '}' && i + 1 < tmpl.size() && tmpl[i + 1] == '}') {
            out += '}';
            i += 2;
        } else {
            out += tmpl[i++];
        }
    }
    return out;
}

std::string format(const std::string& key, const std::map<std::string, std::string>& args)
{
    return formatTemplate(get(key), args);
}

std::vector<Language> languages()
{
    std::vector<Language> out;
    std::string index;
    readFile(assetPath("i18n/index.txt"), index);
    size_t p = 0;
    while (p < index.size()) {
        size_t e = index.find('\n', p);
        if (e == std::string::npos) e = index.size();
        std::string file = index.substr(p, e - p);
        p = e + 1;
        if (file.size() <= 5) continue;
        Json data = loadJsonFile(assetPath("i18n/" + file));
        std::string name = data.getString("lang_name");
        if (!name.empty()) out.push_back({file.substr(0, file.size() - 5), name});
    }
    return out;
}

}  // namespace Text

namespace Bindings {

const char* const ACTIONS[4] = {"jump", "move_left", "move_right", "pause"};

static std::map<std::string, std::string> defaults()
{
    return {{"jump", "Cross"}, {"move_left", "Left"}, {"move_right", "Right"}, {"pause", "Options"}};
}

std::map<std::string, std::string> load()
{
    std::map<std::string, std::string> out = defaults();
    Json saved = Config::read("hotkeys", Json(), "controls.json");
    if (!saved.isObject()) {
        save(out);
        return out;
    }
    for (auto& kv : saved.obj)
        if (kv.second.isString()) out[kv.first] = kv.second.str;
    return out;
}

void save(const std::map<std::string, std::string>& bindings)
{
    Json obj = Json::object();
    for (const char* action : ACTIONS) {
        auto it = bindings.find(action);
        if (it != bindings.end()) obj.set(action, Json::string(it->second));
    }
    Config::write("hotkeys", obj, "controls.json");
}

}  // namespace Bindings
