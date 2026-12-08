/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include <gtest/gtest.h>

#include "axiom/base/abi_layout.h"

namespace {

TEST(AbiLayoutTest, EmptyInputReturnsEmptyAssignments) {
    const std::vector<axiom::RegAssignment> out = axiom::assign_abi_registers({});
    EXPECT_TRUE(out.empty());
}

TEST(AbiLayoutTest, MixedFloatAndIntUseIndependentCounters) {
    const axiom::Lane inputs[] = {
        axiom::Lane::Float,
        axiom::Lane::Float,
        axiom::Lane::Int,
        axiom::Lane::Float,
    };
    const std::vector<axiom::RegAssignment> out = axiom::assign_abi_registers(inputs);
    ASSERT_EQ(out.size(), 4U);

    EXPECT_EQ(out[0].lane, axiom::Lane::Float);
    EXPECT_EQ(out[0].index, 0U);
    EXPECT_TRUE(out[0].ok);

    EXPECT_EQ(out[1].lane, axiom::Lane::Float);
    EXPECT_EQ(out[1].index, 1U);
    EXPECT_TRUE(out[1].ok);

    EXPECT_EQ(out[2].lane, axiom::Lane::Int);
    EXPECT_EQ(out[2].index, 0U);
    EXPECT_TRUE(out[2].ok);

    EXPECT_EQ(out[3].lane, axiom::Lane::Float);
    EXPECT_EQ(out[3].index, 2U);
    EXPECT_TRUE(out[3].ok);
}

TEST(AbiLayoutTest, OverflowAtNinthSameLaneMarksOkFalse) {
    const std::vector<axiom::Lane> inputs(9, axiom::Lane::Int);
    const std::vector<axiom::RegAssignment> out = axiom::assign_abi_registers(inputs);
    ASSERT_EQ(out.size(), 9U);

    for (uint32_t i = 0; i < 8U; ++i) {
        EXPECT_EQ(out[i].lane, axiom::Lane::Int);
        EXPECT_EQ(out[i].index, i);
        EXPECT_TRUE(out[i].ok);
    }
    EXPECT_EQ(out[8].lane, axiom::Lane::Int);
    EXPECT_FALSE(out[8].ok);
}

}  // namespace
