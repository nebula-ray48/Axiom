/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/base/struct_layout.h"

namespace axiom {

namespace {

[[nodiscard]] constexpr uint32_t align_up(uint32_t value, uint32_t alignment) noexcept {
    if (alignment <= 1U) {
        return value;
    }
    return ((value + alignment - 1U) / alignment) * alignment;
}

}  // namespace

StructLayout compute_struct_layout(std::span<const FieldSizeAlign> fields) {
    StructLayout out;
    if (fields.empty()) {
        return out;
    }

    out.field_offsets.reserve(fields.size());
    uint32_t offset = 0;

    for (const FieldSizeAlign& field : fields) {
        const uint32_t align = (field.align == 0U) ? 1U : field.align;
        offset = align_up(offset, align);
        out.field_offsets.push_back(offset);
        offset += field.size;
        if (align > out.max_align) {
            out.max_align = align;
        }
    }

    out.total_size = align_up(offset, out.max_align);
    return out;
}

}  // namespace axiom
