/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/lsp/json.h"

#include <charconv>
#include <cstdio>
#include <cstdlib>

namespace axiom::lsp {

namespace {

constexpr int kMaxJsonDepth = 64;

struct JsonParser {
    std::string_view input;
    size_t           pos   = 0;
    int              depth = 0;

    void skip_ws() noexcept {
        while (pos < input.size()) {
            const char c = input[pos];
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                ++pos;
            } else {
                break;
            }
        }
    }

    [[nodiscard]] bool parse_value(JsonValue& out) {
        if (depth >= kMaxJsonDepth) {
            return false;
        }
        skip_ws();
        if (pos >= input.size()) {
            return false;
        }

        const char c = input[pos];
        if (c == '"') {
            std::string s;
            if (!parse_string(s)) {
                return false;
            }
            out = JsonValue::make_string(std::move(s));
            return true;
        }
        if (c == '{') {
            return parse_object(out);
        }
        if (c == '[') {
            return parse_array(out);
        }
        if (c == 't') {
            if (input.substr(pos).starts_with("true")) {
                pos += 4;
                out = JsonValue::make_bool(true);
                return true;
            }
            return false;
        }
        if (c == 'f') {
            if (input.substr(pos).starts_with("false")) {
                pos += 5;
                out = JsonValue::make_bool(false);
                return true;
            }
            return false;
        }
        if (c == 'n') {
            if (input.substr(pos).starts_with("null")) {
                pos += 4;
                out = JsonValue::make_null();
                return true;
            }
            return false;
        }
        if (c == '-' || (c >= '0' && c <= '9')) {
            return parse_number(out);
        }
        return false;
    }

    [[nodiscard]] bool parse_hex4(uint32_t& codepoint) noexcept {
        if (pos + 4 > input.size()) {
            return false;
        }
        uint32_t acc = 0;
        for (size_t i = 0; i < 4; ++i) {
            const char h = input[pos + i];
            acc <<= 4U;
            if (h >= '0' && h <= '9') {
                acc |= static_cast<uint32_t>(h - '0');
            } else if (h >= 'a' && h <= 'f') {
                acc |= static_cast<uint32_t>(10 + (h - 'a'));
            } else if (h >= 'A' && h <= 'F') {
                acc |= static_cast<uint32_t>(10 + (h - 'A'));
            } else {
                return false;
            }
        }
        pos += 4;
        codepoint = acc;
        return true;
    }

    static void append_utf8(std::string& dst, uint32_t cp) {
        if (cp <= 0x7FU) {
            dst.push_back(static_cast<char>(cp));
        } else if (cp <= 0x7FFU) {
            dst.push_back(static_cast<char>(0xC0U | ((cp >> 6U) & 0x1FU)));
            dst.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else if (cp <= 0xFFFFU) {
            dst.push_back(static_cast<char>(0xE0U | ((cp >> 12U) & 0x0FU)));
            dst.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            dst.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        } else {
            dst.push_back(static_cast<char>(0xF0U | ((cp >> 18U) & 0x07U)));
            dst.push_back(static_cast<char>(0x80U | ((cp >> 12U) & 0x3FU)));
            dst.push_back(static_cast<char>(0x80U | ((cp >> 6U) & 0x3FU)));
            dst.push_back(static_cast<char>(0x80U | (cp & 0x3FU)));
        }
    }

    [[nodiscard]] bool parse_string(std::string& out) {
        if (pos >= input.size() || input[pos] != '"') {
            return false;
        }
        ++pos;
        out.clear();

        while (pos < input.size()) {
            const char c = input[pos++];
            if (c == '"') {
                return true;
            }
            if (static_cast<unsigned char>(c) < 0x20U) {
                return false;
            }
            if (c != '\\') {
                out.push_back(c);
                continue;
            }
            if (pos >= input.size()) {
                return false;
            }
            const char esc = input[pos++];
            switch (esc) {
                case '"':  out.push_back('"'); break;
                case '\\': out.push_back('\\'); break;
                case '/':  out.push_back('/'); break;
                case 'b':  out.push_back('\b'); break;
                case 'f':  out.push_back('\f'); break;
                case 'n':  out.push_back('\n'); break;
                case 'r':  out.push_back('\r'); break;
                case 't':  out.push_back('\t'); break;
                case 'u': {
                    uint32_t cp = 0;
                    if (!parse_hex4(cp)) {
                        return false;
                    }
                    if (cp >= 0xD800U && cp <= 0xDBFFU && pos + 2 <= input.size() &&
                        input[pos] == '\\' && input[pos + 1] == 'u') {
                        pos += 2;
                        uint32_t low = 0;
                        if (!parse_hex4(low) || low < 0xDC00U || low > 0xDFFFU) {
                            return false;
                        }
                        cp = 0x10000U + (((cp - 0xD800U) << 10U) | (low - 0xDC00U));
                    }
                    append_utf8(out, cp);
                    break;
                }
                default:
                    return false;
            }
        }
        return false;
    }

    [[nodiscard]] bool parse_number(JsonValue& out) {
        const size_t start = pos;
        if (input[pos] == '-') {
            ++pos;
        }
        if (pos >= input.size() || input[pos] < '0' || input[pos] > '9') {
            return false;
        }
        if (input[pos] == '0') {
            ++pos;
        } else {
            while (pos < input.size() && input[pos] >= '0' && input[pos] <= '9') {
                ++pos;
            }
        }

        bool is_float = false;
        if (pos < input.size() && input[pos] == '.') {
            is_float = true;
            ++pos;
            if (pos >= input.size() || input[pos] < '0' || input[pos] > '9') {
                return false;
            }
            while (pos < input.size() && input[pos] >= '0' && input[pos] <= '9') {
                ++pos;
            }
        }
        if (pos < input.size() && (input[pos] == 'e' || input[pos] == 'E')) {
            is_float = true;
            ++pos;
            if (pos < input.size() && (input[pos] == '+' || input[pos] == '-')) {
                ++pos;
            }
            if (pos >= input.size() || input[pos] < '0' || input[pos] > '9') {
                return false;
            }
            while (pos < input.size() && input[pos] >= '0' && input[pos] <= '9') {
                ++pos;
            }
        }

        const std::string_view token = input.substr(start, pos - start);
        if (!is_float) {
            int64_t val = 0;
            auto    res = std::from_chars(token.data(), token.data() + token.size(), val);
            if (res.ec == std::errc{} && res.ptr == token.data() + token.size()) {
                out = JsonValue::make_int(val);
                return true;
            }
        }

        std::string buf(token);
        char*       end_ptr = nullptr;
        const double d      = std::strtod(buf.c_str(), &end_ptr);
        if (end_ptr != buf.c_str() + buf.size()) {
            return false;
        }
        out = JsonValue::make_double(d);
        return true;
    }

    [[nodiscard]] bool parse_array(JsonValue& out) {
        if (pos >= input.size() || input[pos] != '[') {
            return false;
        }
        ++pos;
        ++depth;

        out = JsonValue::make_array();
        skip_ws();
        if (pos < input.size() && input[pos] == ']') {
            ++pos;
            --depth;
            return true;
        }

        while (true) {
            JsonValue elem;
            if (!parse_value(elem)) {
                --depth;
                return false;
            }
            out.arr_val.push_back(std::move(elem));
            skip_ws();
            if (pos >= input.size()) {
                --depth;
                return false;
            }
            if (input[pos] == ']') {
                ++pos;
                --depth;
                return true;
            }
            if (input[pos] != ',') {
                --depth;
                return false;
            }
            ++pos;
        }
    }

    [[nodiscard]] bool parse_object(JsonValue& out) {
        if (pos >= input.size() || input[pos] != '{') {
            return false;
        }
        ++pos;
        ++depth;

        out = JsonValue::make_object();
        skip_ws();
        if (pos < input.size() && input[pos] == '}') {
            ++pos;
            --depth;
            return true;
        }

        while (true) {
            skip_ws();
            std::string key;
            if (!parse_string(key)) {
                --depth;
                return false;
            }
            skip_ws();
            if (pos >= input.size() || input[pos] != ':') {
                --depth;
                return false;
            }
            ++pos;

            JsonValue val;
            if (!parse_value(val)) {
                --depth;
                return false;
            }
            out.set(std::move(key), std::move(val));

            skip_ws();
            if (pos >= input.size()) {
                --depth;
                return false;
            }
            if (input[pos] == '}') {
                ++pos;
                --depth;
                return true;
            }
            if (input[pos] != ',') {
                --depth;
                return false;
            }
            ++pos;
        }
    }
};

void append_escaped_string(std::string& out, std::string_view str) {
    out.push_back('"');
    for (size_t i = 0; i < str.size(); ++i) {
        const unsigned char c = static_cast<unsigned char>(str[i]);
        switch (c) {
            case '"':  out += "\\\""; break;
            case '\\': out += "\\\\"; break;
            case '\b': out += "\\b"; break;
            case '\f': out += "\\f"; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (c < 0x20U) {
                    char buf[8];
                    std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned int>(c));
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
                break;
        }
    }
    out.push_back('"');
}

void dump_value(std::string& out, const JsonValue& val) {
    switch (val.kind) {
        case JsonKind::Null:
            out += "null";
            break;
        case JsonKind::Bool:
            out += (val.bool_val ? "true" : "false");
            break;
        case JsonKind::Int:
            out += std::to_string(val.int_val);
            break;
        case JsonKind::Double: {
            char buf[64];
            std::snprintf(buf, sizeof(buf), "%.15g", val.double_val);
            out += buf;
            break;
        }
        case JsonKind::String:
            append_escaped_string(out, val.str_val);
            break;
        case JsonKind::Array:
            out.push_back('[');
            for (size_t i = 0; i < val.arr_val.size(); ++i) {
                if (i > 0) {
                    out.push_back(',');
                }
                dump_value(out, val.arr_val[i]);
            }
            out.push_back(']');
            break;
        case JsonKind::Object: {
            out.push_back('{');
            const size_t n = val.obj_keys.size();
            for (size_t i = 0; i < n; ++i) {
                if (i > 0) {
                    out.push_back(',');
                }
                append_escaped_string(out, val.obj_keys[i]);
                out.push_back(':');
                if (i < val.obj_vals.size()) {
                    dump_value(out, val.obj_vals[i]);
                } else {
                    out += "null";
                }
            }
            out.push_back('}');
            break;
        }
    }
}

}  // namespace

bool parse_json(std::string_view input, JsonValue& out) {
    JsonParser parser{ .input = input };
    if (!parser.parse_value(out)) {
        return false;
    }
    parser.skip_ws();
    return parser.pos == parser.input.size();
}

std::string dump_json(const JsonValue& val) {
    std::string out;
    dump_value(out, val);
    return out;
}

}  // namespace axiom::lsp
