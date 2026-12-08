#include "json.h"

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

const Json* Json::get(const std::string& key) const {
    if (type != Object) return nullptr;
    for (auto& kv : obj)
        if (kv.first == key) return &kv.second;
    return nullptr;
}

Json& Json::set(const std::string& key, const Json& value) {
    if (type != Object) { *this = object(); }
    for (auto& kv : obj)
        if (kv.first == key) { kv.second = value; return kv.second; }
    obj.emplace_back(key, value);
    return obj.back().second;
}

void Json::erase(const std::string& key) {
    for (size_t i = 0; i < obj.size(); i++)
        if (obj[i].first == key) { obj.erase(obj.begin() + i); return; }
}

std::string Json::getString(const std::string& key, const std::string& def) const {
    const Json* v = get(key);
    return (v && v->type == String) ? v->str : def;
}

double Json::getNumber(const std::string& key, double def) const {
    const Json* v = get(key);
    return (v && v->type == Number) ? v->num : def;
}

bool Json::getBool(const std::string& key, bool def) const {
    const Json* v = get(key);
    return (v && v->type == Bool) ? v->b : def;
}

std::string Json::toText() const {
    switch (type) {
    case String: return str;
    case Number: {
        char buf[64];
        if (isInt || (num == std::floor(num) && std::fabs(num) < 1e15)) snprintf(buf, sizeof buf, "%lld", (long long)num);
        else snprintf(buf, sizeof buf, "%.17g", num);
        return buf;
    }
    case Bool: return b ? "True" : "False";
    case Null: return "None";
    default: return dump();
    }
}

// ---------------------------------------------------------------- parsing

namespace {
struct Parser {
    const char* p;
    const char* end;
    bool ok = true;

    void ws() { while (p < end && (*p == ' ' || *p == '\t' || *p == '\n' || *p == '\r')) p++; }

    static void putUtf8(std::string& out, uint32_t cp) {
        if (cp < 0x80) out += (char)cp;
        else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 0x3F)); }
        else if (cp < 0x10000) {
            out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F));
        } else {
            out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 0x3F));
            out += (char)(0x80 | ((cp >> 6) & 0x3F)); out += (char)(0x80 | (cp & 0x3F));
        }
    }

    bool hex4(uint32_t& v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; i++) {
            char c = *p++;
            v <<= 4;
            if (c >= '0' && c <= '9') v |= c - '0';
            else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
            else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
            else return false;
        }
        return true;
    }

    bool parseString(std::string& out) {
        if (p >= end || *p != '"') return false;
        p++;
        while (p < end && *p != '"') {
            char c = *p++;
            if (c != '\\') { out += c; continue; }
            if (p >= end) return false;
            char e = *p++;
            switch (e) {
            case '"': out += '"'; break;
            case '\\': out += '\\'; break;
            case '/': out += '/'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'n': out += '\n'; break;
            case 'r': out += '\r'; break;
            case 't': out += '\t'; break;
            case 'u': {
                uint32_t cp;
                if (!hex4(cp)) return false;
                if (cp >= 0xD800 && cp <= 0xDBFF && end - p >= 6 && p[0] == '\\' && p[1] == 'u') {
                    const char* save = p;
                    p += 2;
                    uint32_t lo;
                    if (hex4(lo) && lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                    else p = save;
                }
                putUtf8(out, cp);
                break;
            }
            default: return false;
            }
        }
        if (p >= end) return false;
        p++;
        return true;
    }

    Json value(int depth) {
        Json j;
        if (depth > 64) { ok = false; return j; }
        ws();
        if (p >= end) { ok = false; return j; }
        char c = *p;
        if (c == '{') {
            p++;
            j.type = Json::Object;
            ws();
            if (p < end && *p == '}') { p++; return j; }
            while (ok) {
                ws();
                std::string key;
                if (!parseString(key)) { ok = false; break; }
                ws();
                if (p >= end || *p != ':') { ok = false; break; }
                p++;
                Json v = value(depth + 1);
                j.set(key, v);
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == '}') { p++; break; }
                ok = false;
            }
        } else if (c == '[') {
            p++;
            j.type = Json::Array;
            ws();
            if (p < end && *p == ']') { p++; return j; }
            while (ok) {
                j.arr.push_back(value(depth + 1));
                ws();
                if (p < end && *p == ',') { p++; continue; }
                if (p < end && *p == ']') { p++; break; }
                ok = false;
            }
        } else if (c == '"') {
            j.type = Json::String;
            if (!parseString(j.str)) ok = false;
        } else if (end - p >= 4 && !strncmp(p, "true", 4)) { p += 4; j = Json::boolean(true); }
        else if (end - p >= 5 && !strncmp(p, "false", 5)) { p += 5; j = Json::boolean(false); }
        else if (end - p >= 4 && !strncmp(p, "null", 4)) { p += 4; }
        else if (c == '-' || (c >= '0' && c <= '9')) {
            const char* start = p;
            bool isInt = true;
            if (*p == '-') p++;
            while (p < end && ((*p >= '0' && *p <= '9') || *p == '.' || *p == 'e' || *p == 'E' || *p == '+' || *p == '-')) {
                if (*p == '.' || *p == 'e' || *p == 'E') isInt = false;
                p++;
            }
            std::string num(start, p);
            j.type = Json::Number;
            j.num = strtod(num.c_str(), nullptr);
            j.isInt = isInt;
        } else {
            ok = false;
        }
        return j;
    }
};

void escapeTo(std::string& out, const std::string& s) {
    out += '"';
    for (unsigned char c : s) {
        switch (c) {
        case '"': out += "\\\""; break;
        case '\\': out += "\\\\"; break;
        case '\n': out += "\\n"; break;
        case '\r': out += "\\r"; break;
        case '\t': out += "\\t"; break;
        default:
            if (c < 0x20) { char buf[8]; snprintf(buf, sizeof buf, "\\u%04x", c); out += buf; }
            else out += (char)c;
        }
    }
    out += '"';
}
}  // namespace

Json Json::parse(const std::string& text, bool* ok) {
    Parser ps{text.data(), text.data() + text.size()};
    Json j = ps.value(0);
    ps.ws();
    if (ps.p != ps.end) ps.ok = false;
    if (ok) *ok = ps.ok;
    return ps.ok ? j : Json();
}

void Json::dumpTo(std::string& out, int indent, int depth) const {
    auto newline = [&](int d) {
        if (indent < 0) return;
        out += '\n';
        out.append((size_t)(indent * d), ' ');
    };
    switch (type) {
    case Null: out += "null"; break;
    case Bool: out += b ? "true" : "false"; break;
    case Number: {
        char buf[64];
        if (isInt) snprintf(buf, sizeof buf, "%lld", (long long)num);
        else if (std::isfinite(num)) {
            snprintf(buf, sizeof buf, "%.17g", num);
            // keep it a float for Python (e.g. "50.0", not "50")
            if (!strpbrk(buf, ".eEn")) strcat(buf, ".0");
        } else snprintf(buf, sizeof buf, "0");
        out += buf;
        break;
    }
    case String: escapeTo(out, str); break;
    case Array:
        out += '[';
        for (size_t i = 0; i < arr.size(); i++) {
            if (i) out += indent < 0 ? ", " : ",";
            newline(depth + 1);
            arr[i].dumpTo(out, indent, depth + 1);
        }
        if (!arr.empty()) newline(depth);
        out += ']';
        break;
    case Object:
        out += '{';
        for (size_t i = 0; i < obj.size(); i++) {
            if (i) out += indent < 0 ? ", " : ",";
            newline(depth + 1);
            escapeTo(out, obj[i].first);
            out += ": ";
            obj[i].second.dumpTo(out, indent, depth + 1);
        }
        if (!obj.empty()) newline(depth);
        out += '}';
        break;
    }
}

std::string Json::dump(int indent) const {
    std::string out;
    dumpTo(out, indent, 0);
    return out;
}

bool readFile(const std::string& path, std::string& out) {
    FILE* f = fopen(path.c_str(), "rb");
    if (!f) return false;
    out.clear();
    char buf[16384];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0) out.append(buf, n);
    fclose(f);
    return true;
}

bool writeFile(const std::string& path, const std::string& data) {
    FILE* f = fopen(path.c_str(), "wb");
    if (!f) return false;
    bool ok = fwrite(data.data(), 1, data.size(), f) == data.size();
    fclose(f);
    return ok;
}

Json loadJsonFile(const std::string& path) {
    std::string text;
    if (!readFile(path, text)) return Json();
    bool ok;
    Json j = Json::parse(text, &ok);
    if (!ok) printf("Invalid JSON in: %s\n", path.c_str());
    return j;
}
