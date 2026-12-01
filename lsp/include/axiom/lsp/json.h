/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace axiom::lsp {

enum class JsonKind : uint8_t {
    Null,
    Bool,
    Int,
    Double,
    String,
    Array,
    Object,
};

struct JsonValue {
    JsonKind                 kind       = JsonKind::Null;
    bool                     bool_val   = false;
    int64_t                  int_val    = 0;
    double                   double_val = 0.0;
    std::string              str_val;
    std::vector<JsonValue>   arr_val;
    std::vector<std::string> obj_keys;
    std::vector<JsonValue>   obj_vals;

    [[nodiscard]] static JsonValue make_null() { return JsonValue{}; }

    [[nodiscard]] static JsonValue make_bool(bool v) {
        return JsonValue{ .kind = JsonKind::Bool, .bool_val = v };
    }

    [[nodiscard]] static JsonValue make_int(int64_t v) {
        return JsonValue{ .kind = JsonKind::Int, .int_val = v };
    }

    [[nodiscard]] static JsonValue make_double(double v) {
        return JsonValue{ .kind = JsonKind::Double, .double_val = v };
    }

    [[nodiscard]] static JsonValue make_string(std::string v) {
        JsonValue out;
        out.kind    = JsonKind::String;
        out.str_val = std::move(v);
        return out;
    }

    [[nodiscard]] static JsonValue make_array() {
        JsonValue out;
        out.kind = JsonKind::Array;
        return out;
    }

    [[nodiscard]] static JsonValue make_object() {
        JsonValue out;
        out.kind = JsonKind::Object;
        return out;
    }

    void push_back(JsonValue elem) {
        kind = JsonKind::Array;
        arr_val.push_back(std::move(elem));
    }

    void set(std::string key, JsonValue val) {
        kind = JsonKind::Object;
        for (size_t i = 0; i < obj_keys.size(); ++i) {
            if (obj_keys[i] == key) {
                obj_vals[i] = std::move(val);
                return;
            }
        }
        obj_keys.push_back(std::move(key));
        obj_vals.push_back(std::move(val));
    }

    [[nodiscard]] const JsonValue* find(std::string_view key) const noexcept {
        if (kind != JsonKind::Object) {
            return nullptr;
        }
        const size_t n = obj_keys.size();
        for (size_t i = 0; i < n; ++i) {
            if (obj_keys[i] == key && i < obj_vals.size()) {
                return &obj_vals[i];
            }
        }
        return nullptr;
    }

    [[nodiscard]] std::string_view as_string(std::string_view fallback = "") const noexcept {
        return (kind == JsonKind::String) ? std::string_view(str_val) : fallback;
    }

    [[nodiscard]] int64_t as_int(int64_t fallback = 0) const noexcept {
        if (kind == JsonKind::Int) {
            return int_val;
        }
        if (kind == JsonKind::Double) {
            return static_cast<int64_t>(double_val);
        }
        return fallback;
    }
};

[[nodiscard]] bool        parse_json(std::string_view input, JsonValue& out);
[[nodiscard]] std::string dump_json(const JsonValue& val);

}  // namespace axiom::lsp
