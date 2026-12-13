#include "json.h"

#include <cstdlib>

namespace {

const Json emptyJson;

class Parser {
public:
    explicit Parser(const std::string& text) : text(text) {}

    Json value() {
        skipSpace();
        if(at >= text.size()) return {};
        const char c = text[at];
        if(c == '{') return object();
        if(c == '[') return array();
        if(c == '"') {
            Json result;
            result.type = Json::Type::String;
            result.string = string();
            return result;
        }
        if(text.compare(at, 4, "true") == 0) return literal(4, true);
        if(text.compare(at, 5, "false") == 0) return literal(5, false);
        if(text.compare(at, 4, "null") == 0) {
            at += 4;
            return {};
        }
        return number();
    }

private:
    const std::string& text;
    size_t at = 0;

    void skipSpace() {
        while (at < text.size() && std::isspace(static_cast<unsigned char>(text[at]))) ++at;
    }

    Json literal(size_t length, bool value) {
        at += length;
        Json result;
        result.type = Json::Type::Bool;
        result.boolean = value;
        return result;
    }

    Json number() {
        const char* start = text.c_str() + at;
        char* end = nullptr;
        const double value = std::strtod(start, &end);
        if(end == start) {
            at = text.size();
            return {};
        }
        at += end - start;
        Json result;
        result.type = Json::Type::Number;
        result.number = value;
        return result;
    }

    static void appendUtf8(std::string& out, unsigned code) {
        if(code < 0x80) {
            out += (char)code;
        } else if(code < 0x800) {
            out += static_cast<char>(0xC0 | (code >> 6));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else if(code < 0x10000) {
            out += static_cast<char>(0xE0 | (code >> 12));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        } else {
            out += static_cast<char>(0xF0 | (code >> 18));
            out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
            out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
            out += static_cast<char>(0x80 | (code & 0x3F));
        }
    }

    unsigned hex4() {
        unsigned code = 0;
        for (int i = 0; i < 4 && at < text.size(); ++i, ++at) {
            const char c = text[at];
            code = code * 16 + (c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : 0);
        }
        return code;
    }

    std::string string() {
        std::string out;
        ++at;
        while (at < text.size() && text[at] != '"') {
            char c = text[at++];
            if(c != '\\' || at >= text.size()) {
                out += c;
                continue;
            }
            c = text[at++];
            switch (c) {
            case 'n': out += '\n'; break;
            case 't': out += '\t'; break;
            case 'r': out += '\r'; break;
            case 'b': out += '\b'; break;
            case 'f': out += '\f'; break;
            case 'u': {
                unsigned code = hex4();
                if(code >= 0xD800 && code < 0xDC00 && text.compare(at, 2, "\\u") == 0) {
                    at += 2;
                    const unsigned low = hex4();
                    code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
                }
                appendUtf8(out, code);
                break;
            }
            default: out += c; break;
            }
        }
        ++at;
        return out;
    }

    Json array() {
        Json result;
        result.type = Json::Type::Array;
        ++at;
        skipSpace();
        if(at < text.size() && text[at] == ']') {
            ++at;
            return result;
        }
        while (at < text.size()) {
            result.items.push_back(value());
            skipSpace();
            if(at < text.size() && text[at] == ',') {
                ++at;
                continue;
            }
            ++at;
            break;
        }
        return result;
    }

    Json object() {
        Json result;
        result.type = Json::Type::Object;
        ++at;
        skipSpace();
        if(at < text.size() && text[at] == '}') {
            ++at;
            return result;
        }
        while (at < text.size()) {
            skipSpace();
            const std::string key = string();
            skipSpace();
            ++at;
            result.fields[key] = value();
            skipSpace();
            if(at < text.size() && text[at] == ',') {
                ++at;
                continue;
            }
            ++at;
            break;
        }
        return result;
    }
};

}

Json Json::parse(const std::string& text) {
    return Parser(text).value();
}

const Json& Json::operator[](const std::string& key) const {
    const auto found = fields.find(key);
    return found == fields.end() ? emptyJson : found->second;
}

const Json& Json::operator[](size_t index) const {
    return index < items.size() ? items[index] : emptyJson;
}

std::string jsonQuote(const std::string& text) {
    std::string out = "\"";
    for (const char c : text) {
        if(c == '"' || c == '\\') {
            out += '\\';
            out += c;
        } else if(static_cast<unsigned char>(c) < 0x20) {
            char escaped[8];
            std::snprintf(escaped, sizeof escaped, "\\u%04x", c);
            out += escaped;
        } else {
            out += c;
        }
    }
    return out + "\"";
}
