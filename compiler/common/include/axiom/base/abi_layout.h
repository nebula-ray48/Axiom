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

enum class Lane : uint8_t {
    Int,
    Float,
};

struct RegAssignment {
    Lane     lane  { Lane::Int };
    uint32_t index { 0 };
    bool     ok    { false };
};

/// 値型フィールド群（Int / Float）の並びに対して ARM64 ABI レジスタ（w0..w7 / s0..s7）を割り当てる。
[[nodiscard]] std::vector<RegAssignment> assign_abi_registers(std::span<const Lane> inputs);

}  // namespace axiom
