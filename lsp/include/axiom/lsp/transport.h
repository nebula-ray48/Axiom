/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <iosfwd>
#include <string>
#include <string_view>

namespace axiom::lsp {

/// Reads one Content-Length framed LSP payload from `in`. Returns false on EOF or invalid framing.
[[nodiscard]] bool read_lsp_message(std::istream& in, std::string& out_body);

/// Writes one Content-Length framed LSP payload to `out` and flushes.
void write_lsp_message(std::ostream& out, std::string_view body);

}  // namespace axiom::lsp
