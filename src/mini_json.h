#pragma once

#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <map>
#include <string>
#include <vector>

struct JsonVal {
    enum class Type { Null, Bool, Number, String, Array, Object };

    Type type = Type::Null;
    bool b = false;
    double num = 0.0;
    std::string str;
    std::vector<JsonVal> arr;
    std::map<std::string, JsonVal> obj;

    bool IsNull() const { return type == Type::Null; }
    bool IsBool() const { return type == Type::Bool; }
    bool IsNumber() const { return type == Type::Number; }
    bool IsString() const { return type == Type::String; }
    bool IsArray() const { return type == Type::Array; }
    bool IsObject() const { return type == Type::Object; }

    static JsonVal MakeObject() {
        JsonVal v;
        v.type = Type::Object;
        return v;
    }
    static JsonVal MakeString(std::string s) {
        JsonVal v;
        v.type = Type::String;
        v.str = std::move(s);
        return v;
    }

    const JsonVal* Get(const std::string& key) const {
        if (type != Type::Object) return nullptr;
        auto it = obj.find(key);
        return (it == obj.end()) ? nullptr : &it->second;
    }

    JsonVal& EnsureObject(const std::string& key) {
        if (type != Type::Object) {
            type = Type::Object;
            obj.clear();
        }
        auto& child = obj[key];
        if (child.type != Type::Object) {
            child.type = Type::Object;
            child.obj.clear();
        }
        return child;
    }

    int64_t AsInt(int64_t fallback = 0) const {
        return (type == Type::Number) ? static_cast<int64_t>(std::llround(num)) : fallback;
    }

    std::string AsString(const std::string& fallback = "") const {
        return (type == Type::String) ? str : fallback;
    }
};

namespace mini_json {

class Parser {
public:
    explicit Parser(const std::string& s) : s_(s) {}

    bool Parse(JsonVal& out) {
        SkipWs();
        if (!ParseValue(out)) return false;
        SkipWs();
        return true;
    }

private:
    const std::string& s_;
    size_t pos_ = 0;

    void SkipWs() {
        while (pos_ < s_.size()) {
            char c = s_[pos_];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') ++pos_;
            else break;
        }
    }

    bool ParseValue(JsonVal& out) {
        SkipWs();
        if (pos_ >= s_.size()) return false;
        char c = s_[pos_];
        if (c == '{') return ParseObject(out);
        if (c == '[') return ParseArray(out);
        if (c == '"') {
            out = JsonVal{};
            out.type = JsonVal::Type::String;
            return ParseString(out.str);
        }
        if (c == 't' && s_.compare(pos_, 4, "true") == 0) {
            pos_ += 4;
            out = JsonVal{};
            out.type = JsonVal::Type::Bool;
            out.b = true;
            return true;
        }
        if (c == 'f' && s_.compare(pos_, 5, "false") == 0) {
            pos_ += 5;
            out = JsonVal{};
            out.type = JsonVal::Type::Bool;
            out.b = false;
            return true;
        }
        if (c == 'n' && s_.compare(pos_, 4, "null") == 0) {
            pos_ += 4;
            out = JsonVal{};
            out.type = JsonVal::Type::Null;
            return true;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return ParseNumber(out);
        }
        return false;
    }

    static void AppendUtf8(std::string& out, uint32_t cp) {
        if (cp <= 0x7F) {
            out.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FF) {
            out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0xFFFF) {
            out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        } else if (cp <= 0x10FFFF) {
            out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
            out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
        }
    }

    bool ParseHex4(uint32_t& out) {
        if (pos_ + 4 > s_.size()) return false;
        out = 0;
        for (int i = 0; i < 4; ++i) {
            char c = s_[pos_++];
            out <<= 4;
            if (c >= '0' && c <= '9') out |= static_cast<uint32_t>(c - '0');
            else if (c >= 'a' && c <= 'f') out |= static_cast<uint32_t>(c - 'a' + 10);
            else if (c >= 'A' && c <= 'F') out |= static_cast<uint32_t>(c - 'A' + 10);
            else return false;
        }
        return true;
    }

    bool ParseString(std::string& out) {
        if (pos_ >= s_.size() || s_[pos_] != '"') return false;
        ++pos_;
        out.clear();
        while (pos_ < s_.size()) {
            char c = s_[pos_++];
            if (c == '"') return true;
            if (c == '\\') {
                if (pos_ >= s_.size()) return false;
                char esc = s_[pos_++];
                switch (esc) {
                    case '"': out.push_back('"'); break;
                    case '\\': out.push_back('\\'); break;
                    case '/': out.push_back('/'); break;
                    case 'b': out.push_back('\b'); break;
                    case 'f': out.push_back('\f'); break;
                    case 'n': out.push_back('\n'); break;
                    case 'r': out.push_back('\r'); break;
                    case 't': out.push_back('\t'); break;
                    case 'u': {
                        uint32_t cp = 0;
                        if (!ParseHex4(cp)) return false;
                        if (cp >= 0xD800 && cp <= 0xDBFF && pos_ + 2 <= s_.size() && s_[pos_] == '\\' && s_[pos_ + 1] == 'u') {
                            pos_ += 2;
                            uint32_t low = 0;
                            if (!ParseHex4(low)) return false;
                            if (low >= 0xDC00 && low <= 0xDFFF) {
                                cp = 0x10000 + (((cp - 0xD800) << 10) | (low - 0xDC00));
                            }
                        }
                        AppendUtf8(out, cp);
                        break;
                    }
                    default: out.push_back(esc); break;
                }
            } else {
                out.push_back(c);
            }
        }
        return false;
    }

    bool ParseNumber(JsonVal& out) {
        const char* start = s_.c_str() + pos_;
        char* end = nullptr;
        double val = std::strtod(start, &end);
        if (end == start) return false;
        pos_ = static_cast<size_t>(end - s_.c_str());
        out = JsonVal{};
        out.type = JsonVal::Type::Number;
        out.num = val;
        return true;
    }

    bool ParseArray(JsonVal& out) {
        ++pos_;
        out = JsonVal{};
        out.type = JsonVal::Type::Array;
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == ']') {
            ++pos_;
            return true;
        }
        while (pos_ < s_.size()) {
            JsonVal elem;
            if (!ParseValue(elem)) return false;
            out.arr.push_back(std::move(elem));
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == ']') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }

    bool ParseObject(JsonVal& out) {
        ++pos_;
        out = JsonVal{};
        out.type = JsonVal::Type::Object;
        SkipWs();
        if (pos_ < s_.size() && s_[pos_] == '}') {
            ++pos_;
            return true;
        }
        while (pos_ < s_.size()) {
            SkipWs();
            std::string key;
            if (!ParseString(key)) return false;
            SkipWs();
            if (pos_ >= s_.size() || s_[pos_] != ':') return false;
            ++pos_;
            JsonVal val;
            if (!ParseValue(val)) return false;
            out.obj[std::move(key)] = std::move(val);
            SkipWs();
            if (pos_ < s_.size() && s_[pos_] == ',') {
                ++pos_;
                continue;
            }
            if (pos_ < s_.size() && s_[pos_] == '}') {
                ++pos_;
                return true;
            }
            return false;
        }
        return false;
    }
};

inline bool Parse(const std::string& text, JsonVal& out) {
    Parser p(text);
    return p.Parse(out);
}

inline void WriteEscaped(const std::string& s, std::string& out) {
    out.push_back('"');
    for (unsigned char c : s) {
        switch (c) {
            case '"': out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20) {
                    char buf[8];
                    snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
}

inline void SerializeInto(const JsonVal& v, std::string& out) {
    switch (v.type) {
        case JsonVal::Type::Null:
            out += "null";
            break;
        case JsonVal::Type::Bool:
            out += v.b ? "true" : "false";
            break;
        case JsonVal::Type::Number: {
            double iptr = 0.0;
            if (std::isfinite(v.num) && std::modf(v.num, &iptr) == 0.0 && std::fabs(v.num) < 9e15) {
                char buf[32];
                snprintf(buf, sizeof(buf), "%lld", static_cast<long long>(iptr));
                out += buf;
            } else {
                char buf[64];
                snprintf(buf, sizeof(buf), "%.15g", v.num);
                out += buf;
            }
            break;
        }
        case JsonVal::Type::String:
            WriteEscaped(v.str, out);
            break;
        case JsonVal::Type::Array:
            out.push_back('[');
            for (size_t i = 0; i < v.arr.size(); ++i) {
                if (i > 0) out.push_back(',');
                SerializeInto(v.arr[i], out);
            }
            out.push_back(']');
            break;
        case JsonVal::Type::Object: {
            out.push_back('{');
            bool first = true;
            for (const auto& kv : v.obj) {
                if (!first) out.push_back(',');
                first = false;
                WriteEscaped(kv.first, out);
                out.push_back(':');
                SerializeInto(kv.second, out);
            }
            out.push_back('}');
            break;
        }
    }
}

inline std::string Serialize(const JsonVal& v) {
    std::string out;
    out.reserve(512);
    SerializeInto(v, out);
    return out;
}

} // namespace mini_json
