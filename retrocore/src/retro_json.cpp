/* retro_json.cpp - minimal JSON DOM parser (for .dur support). */
#include "retro_json.h"
#include <cstdlib>
#include <cstring>

namespace {
struct P {
    const std::string& s; size_t i = 0;
    P(const std::string& t) : s(t) {}
    void skip_ws() { while (i < s.size() && (s[i]==' '||s[i]=='\t'||s[i]=='\n'||s[i]=='\r')) i++; }
    bool parse_value(Json& out) {
        skip_ws();
        if (i >= s.size()) return false;
        char c = s[i];
        if (c == '{') return parse_obj(out);
        if (c == '[') return parse_arr(out);
        if (c == '"') { std::string v; if (!parse_str(v)) return false; out.type = Json::JStr; out.str = v; return true; }
        if (c == 't' && s.compare(i, 4, "true") == 0) { i += 4; out.type = Json::JBool; out.b = true; return true; }
        if (c == 'f' && s.compare(i, 5, "false") == 0) { i += 5; out.type = Json::JBool; out.b = false; return true; }
        if (c == 'n' && s.compare(i, 4, "null") == 0) { i += 4; out.type = Json::JNull; return true; }
        if (c == '-' || (c >= '0' && c <= '9')) return parse_num(out);
        return false;
    }
    bool parse_num(Json& out) {
        size_t st = i;
        if (i < s.size() && (s[i]=='-'||s[i]=='+')) i++;
        while (i < s.size() && ((s[i]>='0'&&s[i]<='9')||s[i]=='.'||s[i]=='e'||s[i]=='E'||s[i]=='-'||s[i]=='+')) i++;
        out.type = Json::JNum; out.num = strtod(s.substr(st, i-st).c_str(), nullptr);
        return true;
    }
    bool parse_str(std::string& v) {
        if (i >= s.size() || s[i] != '"') return false;
        i++;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\' && i < s.size()) {
                char e = s[i++];
                switch (e) {
                    case 'n': v += '\n'; break;
                    case 't': v += '\t'; break;
                    case 'r': v += '\r'; break;
                    case 'b': v += '\b'; break;
                    case 'f': v += '\f'; break;
                    case 'u': {
                        if (i + 4 <= s.size()) {
                            unsigned cp = (unsigned)strtoul(s.substr(i, 4).c_str(), nullptr, 16);
                            i += 4;
                            /* Decode UTF-16 surrogate pair (\uD800-\uDBFF followed by \uDC00-\uDFFF). */
                            if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= s.size() &&
                                s[i] == '\\' && s[i + 1] == 'u') {
                                unsigned lo = (unsigned)strtoul(s.substr(i + 2, 4).c_str(), nullptr, 16);
                                if (lo >= 0xDC00 && lo <= 0xDFFF) {
                                    cp = 0x10000u + ((cp - 0xD800u) << 10) + (lo - 0xDC00u);
                                    i += 6;
                                }
                            }
                            /* Encode as UTF-8 (1..4 bytes). */
                            if (cp < 0x80) {
                                v += (char)cp;
                            } else if (cp < 0x800) {
                                v += (char)(0xC0 | (cp >> 6));
                                v += (char)(0x80 | (cp & 0x3F));
                            } else if (cp < 0x10000) {
                                v += (char)(0xE0 | (cp >> 12));
                                v += (char)(0x80 | ((cp >> 6) & 0x3F));
                                v += (char)(0x80 | (cp & 0x3F));
                            } else if (cp <= 0x10FFFF) {
                                v += (char)(0xF0 | (cp >> 18));
                                v += (char)(0x80 | ((cp >> 12) & 0x3F));
                                v += (char)(0x80 | ((cp >> 6) & 0x3F));
                                v += (char)(0x80 | (cp & 0x3F));
                            }
                        }
                        break;
                    }
                    default: v += e;
                }
            } else v += c;
        }
        if (i >= s.size() || s[i] != '"') return false;
        i++;
        return true;
    }
    bool parse_arr(Json& out) {
        out.type = Json::JArr; i++; /* [ */
        skip_ws();
        if (i < s.size() && s[i] == ']') { i++; return true; }
        for (;;) {
            Json v; if (!parse_value(v)) return false;
            out.arr.push_back(std::move(v));
            skip_ws();
            if (i >= s.size()) return false;
            if (s[i] == ',') { i++; continue; }
            if (s[i] == ']') { i++; return true; }
            return false;
        }
    }
    bool parse_obj(Json& out) {
        out.type = Json::JObj; i++; /* { */
        skip_ws();
        if (i < s.size() && s[i] == '}') { i++; return true; }
        for (;;) {
            skip_ws();
            if (i >= s.size() || s[i] != '"') return false;
            std::string key; if (!parse_str(key)) return false;
            skip_ws();
            if (i >= s.size() || s[i] != ':') return false;
            i++;
            Json v; if (!parse_value(v)) return false;
            out.obj.emplace_back(std::move(key), std::move(v));
            skip_ws();
            if (i >= s.size()) return false;
            if (s[i] == ',') { i++; continue; }
            if (s[i] == '}') { i++; return true; }
            return false;
        }
    }
};
} // namespace

bool json_parse(const std::string& text, Json& out, std::string* err) {
    P p(text);
    bool ok = p.parse_value(out);
    if (!ok && err) *err = "invalid JSON at offset " + std::to_string(p.i);
    return ok;
}
