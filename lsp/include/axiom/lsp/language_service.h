/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace axiom::lsp {

struct LspPosition {
    uint32_t line      = 0; // 0-based
    uint32_t character = 0; // 0-based UTF-16 code units
};

struct LspRange {
    LspPosition start{};
    LspPosition end{};
};

struct LspDiagnostic {
    LspRange    range{};
    uint32_t    severity = 1; // 1 = Error, 2 = Warning, 3 = Info, 4 = Hint
    std::string source   = "axiom";
    std::string message;
};

struct LspCompletionItem {
    std::string label;
    uint32_t    kind = 1; // LSP CompletionItemKind
    std::string detail;
    std::string sort_text;
};

struct LspHover {
    std::string markdown;
    LspRange    range{};
};

/// Stateless analysis entrypoints backed by Tree-sitter + Axiom Frontend (Open-Core).
class LanguageService {
public:
    [[nodiscard]] static std::vector<LspDiagnostic> analyze_diagnostics(std::string_view source);

    [[nodiscard]] static std::vector<LspCompletionItem> complete(std::string_view source,
                                                                 uint32_t         line0,
                                                                 uint32_t         character0);

    [[nodiscard]] static std::optional<LspHover> hover(std::string_view source,
                                                       uint32_t         line0,
                                                       uint32_t         character0);
};

}  // namespace axiom::lsp
