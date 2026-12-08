#pragma once
// Small JSON value type: enough for the game's config/translation files and the
// newline-separated JSON messages of the LAN lobby (compatible with Python's json module).
#include <string>
#include <utility>
#include <vector>

struct Json {
    enum Type { Null, Bool, Number, String, Array, Object };

    Type type = Null;
    bool b = false;
    double num = 0;
    bool isInt = false;  // written without a decimal point (Python ints)
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;  // keeps insertion order like Python dicts

    Json() {}
    static Json boolean(bool v) { Json j; j.type = Bool; j.b = v; return j; }
    static Json integer(long long v) { Json j; j.type = Number; j.num = (double)v; j.isInt = true; return j; }
    static Json number(double v) { Json j; j.type = Number; j.num = v; return j; }
    static Json string(const std::string& v) { Json j; j.type = String; j.str = v; return j; }
    static Json array() { Json j; j.type = Array; return j; }
    static Json object() { Json j; j.type = Object; return j; }

    bool isNull() const { return type == Null; }
    bool isObject() const { return type == Object; }
    bool isArray() const { return type == Array; }
    bool isString() const { return type == String; }
    bool isNumber() const { return type == Number; }

    const Json* get(const std::string& key) const;
    Json& set(const std::string& key, const Json& value);
    void erase(const std::string& key);
    const std::vector<Json>& getArray(const std::string& key) const {
        const Json* v = get(key);
        static const std::vector<Json> empty;
        return v && v->type == Array ? v->arr : empty;
    }
    bool isString(const std::string& key) const {
        const Json* v = get(key);
        return v && v->type == String;
    }

    std::string getString(const std::string& key, const std::string& def = "") const;
    double getNumber(const std::string& key, double def = 0) const;
    bool getBool(const std::string& key, bool def = false) const;

    // Like Python's str(value) for the simple values used in config files
    std::string toText() const;

    static Json parse(const std::string& text, bool* ok = nullptr);
    std::string dump(int indent = -1) const;  // indent < 0: one line (network messages)

private:
    void dumpTo(std::string& out, int indent, int depth) const;
};

bool readFile(const std::string& path, std::string& out);
bool writeFile(const std::string& path, const std::string& data);
Json loadJsonFile(const std::string& path);
