/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/base/struct_layout.h"

namespace axiom {

StructLayout compute_struct_layout(std::span<const FieldSizeAlign> fields) {
    StructLayout out;
    if (fields.empty()) {
        return out;
    }

    out.field_offsets.reserve(fields.size());
    uint32_t offset = 0;

    for (const FieldSizeAlign& field : fields) {
        uint32_t align = field.align;
        if (align == 0U) {
            align = 1U;
        }
        while (offset % align != 0U) {
            offset += 1U;
        }
        out.field_offsets.push_back(offset);
        offset += field.size;
        if (align > out.max_align) {
            out.max_align = align;
        }
    }

    while (offset % out.max_align != 0U) {
        offset += 1U;
    }
    out.total_size = offset;
    return out;
}

}  // namespace axiom
