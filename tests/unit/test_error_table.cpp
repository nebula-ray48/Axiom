/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include <gtest/gtest.h>

#include "axiom/base/error_table.h"

namespace {

TEST(ErrorTableTest, RegistersFindsAndRejectsDuplicates) {
    axiom::ErrorTable table;
    const std::string_view math_vars[] = { "DivByZero", "Overflow" };
    EXPECT_TRUE(axiom::register_error(table, "MathError", math_vars));
    EXPECT_TRUE(axiom::has_error_type(table, "MathError"));
    EXPECT_EQ(axiom::find_error_tag(table, "MathError", "DivByZero"), 1U);
    EXPECT_EQ(axiom::find_error_tag(table, "MathError", "Overflow"), 2U);

    const std::string_view io_vars[] = { "NotFound", "DivByZero" };
    EXPECT_TRUE(axiom::register_error(table, "IoError", io_vars));
    EXPECT_EQ(axiom::find_error_tag(table, "IoError", "NotFound"), 3U);
    EXPECT_EQ(axiom::find_error_tag(table, "IoError", "DivByZero"), 4U);

    EXPECT_FALSE(axiom::register_error(table, "MathError", io_vars));

    const std::string_view dup_vars[] = { "Bad", "Bad" };
    EXPECT_FALSE(axiom::register_error(table, "DupError", dup_vars));
    EXPECT_FALSE(axiom::has_error_type(table, "DupError"));
    EXPECT_EQ(axiom::find_error_tag(table, "DupError", "Bad"), 0U);
    EXPECT_EQ(axiom::find_error_tag(table, "Unknown", "DivByZero"), 0U);
}

}  // namespace
