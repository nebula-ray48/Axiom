/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/base/abi_layout.h"

namespace axiom {

std::vector<RegAssignment> assign_abi_registers(std::span<const Lane> inputs) {
    std::vector<RegAssignment> out;
    uint32_t int_idx = 0;
    uint32_t float_idx = 0;

    for (size_t i = 0; i < inputs.size(); ++i) {
        RegAssignment item;
        item.lane = inputs[i];
        if (inputs[i] == Lane::Int) {
            if (int_idx < 8) {
                item.index = int_idx;
                item.ok = true;
                int_idx++;
            }
        }
        if (inputs[i] == Lane::Float) {
            if (float_idx < 8) {
                item.index = float_idx;
                item.ok = true;
                float_idx++;
            }
        }

        out.push_back(item);
    }
    return out;
}

}  // namespace axiom
