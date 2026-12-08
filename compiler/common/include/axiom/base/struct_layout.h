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
#include <vector>

namespace axiom {

struct FieldSizeAlign {
    uint32_t size  = 0;
    uint32_t align = 1;
};

struct StructLayout {
    uint32_t              total_size = 0;
    uint32_t              max_align  = 1;
    std::vector<uint32_t> field_offsets;
};

/// フィールドの (size, align) 列から C 言語互換のバイトオフセット・全体サイズ・最大アライメントを計算する。
[[nodiscard]] StructLayout compute_struct_layout(std::span<const FieldSizeAlign> fields);

}  // namespace axiom
