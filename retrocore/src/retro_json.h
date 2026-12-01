/* retro_json.h - minimal JSON DOM parser for .dur support. */
#pragma once
#include <string>
#include <vector>
#include <utility>

struct Json {
    enum Type { JNull, JBool, JNum, JStr, JArr, JObj };
    Type type = JNull;
    bool b = false;
    double num = 0;
    std::string str;
    std::vector<Json> arr;
    std::vector<std::pair<std::string, Json>> obj;

    bool isArr() const { return type == JArr; }
    bool isObj() const { return type == JObj; }
    size_t size() const { return type == JArr ? arr.size() : 0; }
    const Json* get(const std::string& key) const {
        if (type != JObj) return nullptr;
        for (const auto& kv : obj) if (kv.first == key) return &kv.second;
        return nullptr;
    }
    double asNum(double dflt = 0) const { return type == JNum ? num : dflt; }
    const std::string& asStr() const { return str; }
};

/* Parse a JSON string. Returns true on success; on failure *err is set. */
bool json_parse(const std::string& text, Json& out, std::string* err = nullptr);
