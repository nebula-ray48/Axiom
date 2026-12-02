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
#include <unordered_map>
#include <vector>

#include "axiom/lsp/json.h"

namespace axiom::lsp {

/// In-process LSP JSON-RPC 2.0 server backed by Axiom Frontend.
class LspServer {
public:
    /// Processes one raw JSON-RPC message and pushes 0+ outgoing JSON payloads (responses / notifications).
    void handle_message(std::string_view raw_json, std::vector<std::string>& out_messages);

    /// Runs the blocking Content-Length stdio loop until `exit` notification or EOF.
    [[nodiscard]] int run(std::istream& in, std::ostream& out);

    [[nodiscard]] bool should_exit() const noexcept { return exit_requested_; }
    [[nodiscard]] int  exit_code() const noexcept { return shutdown_requested_ ? 0 : 1; }

private:
    [[nodiscard]] std::string make_diagnostics_notification(const std::string& uri, std::string_view source) const;
    [[nodiscard]] std::string make_clear_diagnostics_notification(const std::string& uri) const;

    std::unordered_map<std::string, std::string> documents_;
    bool                                         shutdown_requested_ = false;
    bool                                         exit_requested_     = false;
};

}  // namespace axiom::lsp
