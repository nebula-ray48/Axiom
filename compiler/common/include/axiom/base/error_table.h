/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace axiom {

struct ErrorEntry {
    std::string error_name;
    std::string variant_name;
    uint32_t    tag_id { 0 };
};

struct ErrorTable {
    std::vector<std::string> error_names;
    std::vector<ErrorEntry>  entries;
    uint32_t                 next_tag_id { 1 };
};

[[nodiscard]] bool     has_error_type(const ErrorTable& table, std::string_view error_name);
[[nodiscard]] uint32_t find_error_tag(const ErrorTable& table, std::string_view error_name, std::string_view variant_name);
bool                   register_error(ErrorTable& table, std::string_view error_name, std::span<const std::string_view> variants);

}  // namespace axiom
