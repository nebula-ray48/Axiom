/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/base/error_table.h"

namespace axiom {

bool has_error_type(const ErrorTable& table, std::string_view error_name) {
    for (size_t i = 0; i < table.error_names.size(); ++i) {
        if (table.error_names[i] == error_name) {
            return true;
        }
    }
    return false;
}

uint32_t find_error_tag(const ErrorTable& table, std::string_view error_name, std::string_view variant_name) {
    for (size_t i = 0; i < table.entries.size(); ++i) {
        if (table.entries[i].error_name == error_name && table.entries[i].variant_name == variant_name) {
            return table.entries[i].tag_id;
        }
    }
    return 0;
}

bool register_error(ErrorTable& table, std::string_view error_name, std::span<const std::string_view> variants) {
    if (error_name.empty() || has_error_type(table, error_name)) {
        return false;
    }

    for (size_t i = 0; i < variants.size(); ++i) {
        if (variants[i].empty()) {
            return false;
        }
        for (size_t j = 0; j < i; ++j) {
            if (variants[j] == variants[i]) {
                return false;
            }
        }
    }

    table.error_names.push_back(std::string(error_name));
    for (size_t i = 0; i < variants.size(); ++i) {
        table.entries.push_back(ErrorEntry{
            .error_name   = std::string(error_name),
            .variant_name = std::string(variants[i]),
            .tag_id       = table.next_tag_id++,
        });
    }
    return true;
}

}  // namespace axiom
