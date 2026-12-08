/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include <gtest/gtest.h>

#include "axiom/base/struct_layout.h"

namespace {

TEST(StructLayoutTest, EmptyStructHasZeroSizeAndUnitAlign) {
    const axiom::StructLayout layout = axiom::compute_struct_layout({});
    EXPECT_EQ(layout.total_size, 0U);
    EXPECT_EQ(layout.max_align, 1U);
    EXPECT_TRUE(layout.field_offsets.empty());
}

TEST(StructLayoutTest, Vec2F32HasTightPacking) {
    const axiom::FieldSizeAlign fields[] = {
        { .size = 4, .align = 4 },
        { .size = 4, .align = 4 },
    };
    const axiom::StructLayout layout = axiom::compute_struct_layout(fields);
    ASSERT_EQ(layout.field_offsets.size(), 2U);
    EXPECT_EQ(layout.field_offsets[0], 0U);
    EXPECT_EQ(layout.field_offsets[1], 4U);
    EXPECT_EQ(layout.total_size, 8U);
    EXPECT_EQ(layout.max_align, 4U);
}

TEST(StructLayoutTest, MixedPaddingAndTrailingAlignment) {
    const axiom::FieldSizeAlign fields[] = {
        { .size = 1, .align = 1 },
        { .size = 4, .align = 4 },
        { .size = 1, .align = 1 },
    };
    const axiom::StructLayout layout = axiom::compute_struct_layout(fields);
    ASSERT_EQ(layout.field_offsets.size(), 3U);
    EXPECT_EQ(layout.field_offsets[0], 0U);
    EXPECT_EQ(layout.field_offsets[1], 4U);
    EXPECT_EQ(layout.field_offsets[2], 8U);
    EXPECT_EQ(layout.total_size, 12U);
    EXPECT_EQ(layout.max_align, 4U);
}

TEST(StructLayoutTest, EightByteAlignmentLayout) {
    const axiom::FieldSizeAlign fields[] = {
        { .size = 1, .align = 1 },
        { .size = 8, .align = 8 },
        { .size = 4, .align = 4 },
    };
    const axiom::StructLayout layout = axiom::compute_struct_layout(fields);
    ASSERT_EQ(layout.field_offsets.size(), 3U);
    EXPECT_EQ(layout.field_offsets[0], 0U);
    EXPECT_EQ(layout.field_offsets[1], 8U);
    EXPECT_EQ(layout.field_offsets[2], 16U);
    EXPECT_EQ(layout.total_size, 24U);
    EXPECT_EQ(layout.max_align, 8U);
}

TEST(StructLayoutTest, PackedBytesBeforeFourByteField) {
    const axiom::FieldSizeAlign fields[] = {
        { .size = 1, .align = 1 },
        { .size = 1, .align = 1 },
        { .size = 4, .align = 4 },
    };
    const axiom::StructLayout layout = axiom::compute_struct_layout(fields);
    ASSERT_EQ(layout.field_offsets.size(), 3U);
    EXPECT_EQ(layout.field_offsets[0], 0U);
    EXPECT_EQ(layout.field_offsets[1], 1U);
    EXPECT_EQ(layout.field_offsets[2], 4U);
    EXPECT_EQ(layout.total_size, 8U);
    EXPECT_EQ(layout.max_align, 4U);
}

}  // namespace
