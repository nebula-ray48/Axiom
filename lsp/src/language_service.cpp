/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/lsp/language_service.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <iterator>
#include <unordered_set>

#include "axiom/base/compiler.h"
#include "axiom/base/diagnostic.h"
#include "axiom/base/registry.h"
#include "axiom/sema/type_checker.h"
#include "axiom/sema/type_system.h"
#include "axiom/syntax/analyzer.h"
#include "tree_sitter/api.h"

namespace axiom::lsp {

namespace {

// LSP CompletionItemKind subset
constexpr uint32_t kKindFunction      = 3;
constexpr uint32_t kKindField         = 5;
constexpr uint32_t kKindVariable      = 6;
constexpr uint32_t kKindKeyword       = 14;
constexpr uint32_t kKindStruct        = 22;
constexpr uint32_t kKindTypeParameter = 25;

struct ParsedTree {
    TSParser* parser = nullptr;
    TSTree*   tree   = nullptr;
    TSNode    root{};

    explicit ParsedTree(std::string_view source) {
        parser = ts_parser_new();
        ts_parser_set_language(parser, tree_sitter_axiom());
        tree = ts_parser_parse_string(parser, nullptr, source.data(), static_cast<uint32_t>(source.size()));
        root = ts_tree_root_node(tree);
    }

    ParsedTree(const ParsedTree&) = delete;
    ParsedTree& operator=(const ParsedTree&) = delete;

    ~ParsedTree() {
        if (tree != nullptr) {
            ts_tree_delete(tree);
        }
        if (parser != nullptr) {
            ts_parser_delete(parser);
        }
    }
};

[[nodiscard]] std::string_view node_text(std::string_view source, TSNode node) noexcept {
    if (ts_node_is_null(node)) {
        return "";
    }
    const uint32_t start = ts_node_start_byte(node);
    const uint32_t end   = ts_node_end_byte(node);
    if (start > end || end > source.size()) {
        return "";
    }
    return source.substr(start, end - start);
}

// Computes UTF-16 code unit count for a UTF-8 prefix [line_slice.begin(), byte_col].
[[nodiscard]] uint32_t utf8_bytes_to_utf16_cols(std::string_view line_slice, uint32_t byte_col) noexcept {
    const size_t limit = std::min<size_t>(byte_col, line_slice.size());
    uint32_t     utf16 = 0;
    size_t       i     = 0;
    while (i < limit) {
        const auto b = static_cast<unsigned char>(line_slice[i]);
        if (b < 0x80U) {
            ++i;
            ++utf16;
        } else if ((b & 0xE0U) == 0xC0U) {
            i += 2;
            ++utf16;
        } else if ((b & 0xF0U) == 0xE0U) {
            i += 3;
            ++utf16;
        } else if ((b & 0xF8U) == 0xF0U) {
            i += 4;
            utf16 += 2;
        } else {
            ++i;
            ++utf16;
        }
    }
    return utf16;
}

[[nodiscard]] std::string_view get_line_slice(std::string_view source, uint32_t line0, size_t& out_line_start) noexcept {
    uint32_t cur_line = 0;
    size_t   pos      = 0;
    while (cur_line < line0 && pos < source.size()) {
        if (source[pos] == '\n') {
            ++cur_line;
        }
        ++pos;
    }
    out_line_start = pos;
    size_t end     = pos;
    while (end < source.size() && source[end] != '\n') {
        ++end;
    }
    if (end > pos && source[end - 1] == '\r') {
        --end;
    }
    return source.substr(pos, end - pos);
}

[[nodiscard]] uint32_t lsp_pos_to_byte_offset(std::string_view source, uint32_t line0, uint32_t utf16_col) noexcept {
    size_t                 line_start = 0;
    const std::string_view line       = get_line_slice(source, line0, line_start);
    uint32_t               utf16      = 0;
    size_t                 i          = 0;
    while (i < line.size() && utf16 < utf16_col) {
        const auto b = static_cast<unsigned char>(line[i]);
        if (b < 0x80U) {
            ++i;
            ++utf16;
        } else if ((b & 0xE0U) == 0xC0U) {
            i += 2;
            ++utf16;
        } else if ((b & 0xF0U) == 0xE0U) {
            i += 3;
            ++utf16;
        } else if ((b & 0xF8U) == 0xF0U) {
            i += 4;
            utf16 += 2;
        } else {
            ++i;
            ++utf16;
        }
    }
    const size_t clamped = std::min(line_start + std::min(i, line.size()), source.size());
    return static_cast<uint32_t>(clamped);
}

[[nodiscard]] LspPosition byte_offset_to_lsp_pos(std::string_view source, uint32_t byte_offset) noexcept {
    const size_t clamped = std::min<size_t>(byte_offset, source.size());
    uint32_t     line0   = 0;
    size_t       line_start = 0;
    for (size_t i = 0; i < clamped; ++i) {
        if (source[i] == '\n') {
            ++line0;
            line_start = i + 1;
        }
    }
    const auto             line_slice = source.substr(line_start, clamped - line_start);
    const uint32_t         col16      = utf8_bytes_to_utf16_cols(line_slice, static_cast<uint32_t>(line_slice.size()));
    return LspPosition{ .line = line0, .character = col16 };
}

[[nodiscard]] LspRange ts_points_to_lsp_range(std::string_view source, TSPoint start, TSPoint end) noexcept {
    size_t                 dummy      = 0;
    const std::string_view start_line = get_line_slice(source, start.row, dummy);
    const uint32_t         start_col  = utf8_bytes_to_utf16_cols(start_line, start.column);

    uint32_t end_row = end.row;
    uint32_t end_col = 0;
    if (end.row == start.row) {
        end_col = utf8_bytes_to_utf16_cols(start_line, end.column);
        if (end_col <= start_col) {
            end_col = start_col + 1;
        }
    } else {
        const std::string_view end_line = get_line_slice(source, end.row, dummy);
        end_col                         = utf8_bytes_to_utf16_cols(end_line, end.column);
        if (end_col == 0) {
            end_col = 1;
        }
    }

    return LspRange{
        .start = LspPosition{ .line = start.row, .character = start_col },
        .end   = LspPosition{ .line = end_row, .character = end_col },
    };
}

[[nodiscard]] LspRange source_location_to_lsp_range(std::string_view source, SourceLocation loc) noexcept {
    if (!loc.is_valid()) {
        return LspRange{
            .start = LspPosition{ .line = 0, .character = 0 },
            .end   = LspPosition{ .line = 0, .character = 1 },
        };
    }
    const uint32_t         line0      = loc.line - 1U;
    const uint32_t         byte_col0  = (loc.column > 0U) ? (loc.column - 1U) : 0U;
    const uint32_t         byte_len   = std::max<uint32_t>(1U, loc.length);
    size_t                 dummy      = 0;
    const std::string_view line_slice = get_line_slice(source, line0, dummy);
    const uint32_t         start_col  = utf8_bytes_to_utf16_cols(line_slice, byte_col0);
    const uint32_t         end_col    = std::max(start_col + 1U, utf8_bytes_to_utf16_cols(line_slice, byte_col0 + byte_len));
    return LspRange{
        .start = LspPosition{ .line = line0, .character = start_col },
        .end   = LspPosition{ .line = line0, .character = end_col },
    };
}

struct LspNamedType {
    std::string name;
    std::string type;
};

struct LspLocalVar {
    std::string name;
    std::string type;
    bool        is_mutable  = false;
    uint32_t    decl_byte   = 0;
    uint32_t    scope_start = 0;
    uint32_t    scope_end   = 0;
};

struct LspForEachRange {
    std::string entity_name;
    uint32_t    start_byte = 0;
    uint32_t    end_byte   = 0;
};

struct LspFunctionInfo {
    std::string              name;
    std::vector<LspNamedType> params;
    std::string              return_type;
    SourceLocation           name_location{};
    uint32_t                 start_byte = 0;
    uint32_t                 end_byte   = 0;
    std::vector<LspLocalVar> locals;
};

struct LspComponentInfo {
    std::string               name;
    std::vector<LspNamedType> fields;
};

struct LspEntityInfo {
    std::string               name;
    std::vector<std::string>  components;
    std::vector<LspNamedType> own_fields;
};

struct FileSymbolIndex {
    std::vector<LspComponentInfo> components;
    std::vector<LspEntityInfo>    entities;
    std::vector<LspFunctionInfo>  functions;
    std::vector<LspForEachRange>  foreach_ranges;
};

void collect_block_locals(std::string_view source,
                          TSNode           block_node,
                          uint32_t         scope_start,
                          uint32_t         scope_end,
                          LspFunctionInfo& out_func,
                          FileSymbolIndex& out_idx) {
    if (ts_node_is_null(block_node)) {
        return;
    }
    std::vector<TSNode> stack;
    stack.push_back(block_node);

    while (!stack.empty()) {
        TSNode cur = stack.back();
        stack.pop_back();
        if (ts_node_is_null(cur)) {
            continue;
        }

        const char* kind = ts_node_type(cur);
        if (std::strcmp(kind, "variable_declaration") == 0) {
            TSNode name_node = ts_node_child_by_field_name(cur, "name", 4);
            TSNode type_node = ts_node_child_by_field_name(cur, "type", 4);
            TSNode kw_node   = ts_node_child(cur, 0);
            const std::string_view name_sv = node_text(source, name_node);
            if (!name_sv.empty()) {
                out_func.locals.push_back(LspLocalVar{
                    .name        = std::string(name_sv),
                    .type        = std::string(node_text(source, type_node)),
                    .is_mutable  = (!ts_node_is_null(kw_node) && std::strcmp(ts_node_type(kw_node), "var") == 0),
                    .decl_byte   = ts_node_start_byte(cur),
                    .scope_start = scope_start,
                    .scope_end   = scope_end,
                });
            }
            continue;
        }

        if (std::strcmp(kind, "forEach_statement") == 0) {
            TSNode target_node = ts_node_child_by_field_name(cur, "target", 6);
            TSNode body_node   = ts_node_child_by_field_name(cur, "body", 4);
            const std::string_view target_sv = node_text(source, target_node);
            if (!target_sv.empty() && !ts_node_is_null(body_node)) {
                const uint32_t b_start = ts_node_start_byte(body_node);
                const uint32_t b_end   = ts_node_end_byte(body_node);
                out_idx.foreach_ranges.push_back(LspForEachRange{
                    .entity_name = std::string(target_sv),
                    .start_byte  = b_start,
                    .end_byte    = b_end,
                });
                collect_block_locals(source, body_node, b_start, b_end, out_func, out_idx);
            }
            continue;
        }

        if (std::strcmp(kind, "block") == 0 && cur.id != block_node.id) {
            const uint32_t sub_start = ts_node_start_byte(cur);
            const uint32_t sub_end   = ts_node_end_byte(cur);
            collect_block_locals(source, cur, sub_start, sub_end, out_func, out_idx);
            continue;
        }

        const uint32_t n = ts_node_named_child_count(cur);
        for (uint32_t i = n; i > 0; --i) {
            stack.push_back(ts_node_named_child(cur, i - 1U));
        }
    }
}

[[nodiscard]] FileSymbolIndex build_symbol_index(std::string_view source, TSNode root) {
    FileSymbolIndex index;
    if (ts_node_is_null(root)) {
        return index;
    }

    std::vector<TSNode> stack;
    stack.push_back(root);

    while (!stack.empty()) {
        TSNode cur = stack.back();
        stack.pop_back();
        if (ts_node_is_null(cur)) {
            continue;
        }

        const char* kind = ts_node_type(cur);
        if (std::strcmp(kind, "component_declaration") == 0) {
            TSNode name_node = ts_node_child_by_field_name(cur, "name", 4);
            const std::string_view name_sv = node_text(source, name_node);
            if (!name_sv.empty()) {
                LspComponentInfo comp;
                comp.name = std::string(name_sv);
                const uint32_t n = ts_node_named_child_count(cur);
                for (uint32_t i = 0; i < n; ++i) {
                    TSNode ch = ts_node_named_child(cur, i);
                    if (std::strcmp(ts_node_type(ch), "field_definition") == 0) {
                        const std::string_view fname = node_text(source, ts_node_child_by_field_name(ch, "name", 4));
                        const std::string_view ftype = node_text(source, ts_node_child_by_field_name(ch, "type", 4));
                        if (!fname.empty()) {
                            comp.fields.push_back(LspNamedType{ .name = std::string(fname), .type = std::string(ftype) });
                        }
                    }
                }
                index.components.push_back(std::move(comp));
            }
            continue;
        }

        if (std::strcmp(kind, "entity_declaration") == 0) {
            TSNode name_node = ts_node_child_by_field_name(cur, "name", 4);
            const std::string_view name_sv = node_text(source, name_node);
            if (!name_sv.empty()) {
                LspEntityInfo ent;
                ent.name = std::string(name_sv);
                const uint32_t n = ts_node_named_child_count(cur);
                for (uint32_t i = 1; i < n; ++i) {
                    TSNode ch = ts_node_named_child(cur, i);
                    const char* ckind = ts_node_type(ch);
                    if (std::strcmp(ckind, "type_identifier") == 0) {
                        const std::string_view cname = node_text(source, ch);
                        if (!cname.empty()) {
                            ent.components.push_back(std::string(cname));
                        }
                    } else if (std::strcmp(ckind, "field_definition") == 0) {
                        const std::string_view fname = node_text(source, ts_node_child_by_field_name(ch, "name", 4));
                        const std::string_view ftype = node_text(source, ts_node_child_by_field_name(ch, "type", 4));
                        if (!fname.empty()) {
                            ent.own_fields.push_back(LspNamedType{ .name = std::string(fname), .type = std::string(ftype) });
                        }
                    }
                }
                index.entities.push_back(std::move(ent));
            }
            continue;
        }

        if (std::strcmp(kind, "function_declaration") == 0) {
            TSNode name_node = ts_node_child_by_field_name(cur, "name", 4);
            const std::string_view name_sv = node_text(source, name_node);
            if (!name_sv.empty()) {
                LspFunctionInfo fn;
                fn.name          = std::string(name_sv);
                fn.name_location = get_node_location(name_node);
                fn.start_byte    = ts_node_start_byte(cur);
                fn.end_byte      = ts_node_end_byte(cur);

                TSNode ret_node = ts_node_child_by_field_name(cur, "return_type", 11);
                fn.return_type  = ts_node_is_null(ret_node) ? "void" : std::string(node_text(source, ret_node));

                const uint32_t n = ts_node_named_child_count(cur);
                for (uint32_t i = 0; i < n; ++i) {
                    TSNode ch = ts_node_named_child(cur, i);
                    if (std::strcmp(ts_node_type(ch), "parameter_list") == 0) {
                        const uint32_t pc = ts_node_named_child_count(ch);
                        for (uint32_t p = 0; p < pc; ++p) {
                            TSNode param = ts_node_named_child(ch, p);
                            if (std::strcmp(ts_node_type(param), "parameter") == 0) {
                                const std::string_view pname = node_text(source, ts_node_child_by_field_name(param, "name", 4));
                                const std::string_view ptype = node_text(source, ts_node_child_by_field_name(param, "type", 4));
                                if (!pname.empty()) {
                                    fn.params.push_back(LspNamedType{ .name = std::string(pname), .type = std::string(ptype) });
                                }
                            }
                        }
                        break;
                    }
                }

                TSNode body_node = ts_node_child_by_field_name(cur, "body", 4);
                if (!ts_node_is_null(body_node)) {
                    collect_block_locals(source,
                                         body_node,
                                         ts_node_start_byte(body_node),
                                         ts_node_end_byte(body_node),
                                         fn,
                                         index);
                }

                index.functions.push_back(std::move(fn));
            }
            continue;
        }

        const uint32_t n = ts_node_named_child_count(cur);
        for (uint32_t i = n; i > 0; --i) {
            stack.push_back(ts_node_named_child(cur, i - 1U));
        }
    }

    return index;
}

#if defined(AXIOM_HAS_PRIVATE_CORE)
void populate_component_registry(const FileSymbolIndex& index,
                                 StringInterner&        interner,
                                 ComponentRegistry_DOD& comp_reg) {
    for (size_t i = 0; i < index.components.size(); ++i) {
        const auto&    comp       = index.components[i];
        const uint32_t start_idx  = static_cast<uint32_t>(comp_reg.field_names.size());
        uint32_t       field_cnt  = 0;

        for (size_t j = 0; j < comp.fields.size(); ++j) {
            if (!comp.fields[j].type.empty()) {
                comp_reg.field_names.push_back(interner.Intern(comp.fields[j].name));
                comp_reg.field_types.push_back(interner.Intern(comp.fields[j].type));
                ++field_cnt;
            }
        }

        comp_reg.names.push_back(interner.Intern(comp.name));
        comp_reg.field_starts.push_back(start_idx);
        comp_reg.field_counts.push_back(field_cnt);
    }
}
#endif

[[nodiscard]] bool is_ident_char(char c) noexcept {
    const auto u = static_cast<unsigned char>(c);
    return std::isalnum(u) != 0 || c == '_';
}

[[nodiscard]] bool istarts_with(std::string_view text, std::string_view prefix) noexcept {
    if (prefix.empty()) {
        return true;
    }
    if (text.size() < prefix.size()) {
        return false;
    }
    for (size_t i = 0; i < prefix.size(); ++i) {
        const auto a = static_cast<unsigned char>(text[i]);
        const auto b = static_cast<unsigned char>(prefix[i]);
        if (std::tolower(a) != std::tolower(b)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string format_fn_signature(const LspFunctionInfo& fn) {
    std::string sig = "fun " + fn.name + "(";
    for (size_t i = 0; i < fn.params.size(); ++i) {
        if (i > 0) {
            sig += ", ";
        }
        sig += fn.params[i].name + ": " + fn.params[i].type;
    }
    sig += ") -> " + (fn.return_type.empty() ? std::string("void") : fn.return_type);
    return sig;
}

[[nodiscard]] const LspFunctionInfo* find_enclosing_function(const FileSymbolIndex& index, uint32_t offset) noexcept {
    for (size_t i = 0; i < index.functions.size(); ++i) {
        if (offset >= index.functions[i].start_byte && offset <= index.functions[i].end_byte) {
            return &index.functions[i];
        }
    }
    return nullptr;
}

[[nodiscard]] const LspEntityInfo* find_innermost_foreach_entity(const FileSymbolIndex& index, uint32_t offset) noexcept {
    const LspForEachRange* best = nullptr;
    for (size_t i = 0; i < index.foreach_ranges.size(); ++i) {
        const auto& r = index.foreach_ranges[i];
        if (offset >= r.start_byte && offset <= r.end_byte) {
            if (best == nullptr || (r.end_byte - r.start_byte) <= (best->end_byte - best->start_byte)) {
                best = &r;
            }
        }
    }
    if (best == nullptr) {
        return nullptr;
    }
    for (size_t i = 0; i < index.entities.size(); ++i) {
        if (index.entities[i].name == best->entity_name) {
            return &index.entities[i];
        }
    }
    return nullptr;
}

[[nodiscard]] const LspComponentInfo* find_component_by_name(const FileSymbolIndex& index, std::string_view name) noexcept {
    for (size_t i = 0; i < index.components.size(); ++i) {
        if (index.components[i].name == name) {
            return &index.components[i];
        }
    }
    return nullptr;
}

struct BuiltinDef {
    std::string_view name;
    std::string_view params;
    std::string_view return_type;
};

constexpr BuiltinDef kBuiltinFns[] = {
    { .name = "print_i32",  .params = "val: i32",                   .return_type = "void" },
    { .name = "print_f32",  .params = "val: f32",                   .return_type = "void" },
    { .name = "print_bool", .params = "val: bool",                  .return_type = "void" },
    { .name = "abs_i32",    .params = "x: i32",                     .return_type = "i32" },
    { .name = "abs_f32",    .params = "x: f32",                     .return_type = "f32" },
    { .name = "min_i32",    .params = "a: i32, b: i32",             .return_type = "i32" },
    { .name = "min_f32",    .params = "a: f32, b: f32",             .return_type = "f32" },
    { .name = "max_i32",    .params = "a: i32, b: i32",             .return_type = "i32" },
    { .name = "max_f32",    .params = "a: f32, b: f32",             .return_type = "f32" },
    { .name = "clamp_i32",  .params = "x: i32, lo: i32, hi: i32",   .return_type = "i32" },
    { .name = "clamp_f32",  .params = "x: f32, lo: f32, hi: f32",   .return_type = "f32" },
    { .name = "sqrt_f32",   .params = "x: f32",                     .return_type = "f32" },
};

inline std::string format_builtin_signature(const BuiltinDef& fn) {
    std::string sig = "fun ";
    sig += fn.name;
    sig += "(";
    sig += fn.params;
    sig += ") -> ";
    sig += fn.return_type;
    return sig;
}

constexpr std::string_view kPrimitiveTypes[] = {
    "i8", "i16", "i32", "i64",
    "u8", "u16", "u32", "u64",
    "f32", "f64", "bool", "string",
};

constexpr std::string_view kKeywords[] = {
    "pub", "extern", "fun", "component", "entity", "struct", "error",
    "spawn", "forEach", "where", "val", "var",
    "if", "else", "while", "for", "break", "continue", "return",
    "try", "as", "not", "true", "false", "soa", "aos",
};

}  // namespace

std::vector<LspDiagnostic> LanguageService::analyze_diagnostics(std::string_view source) {
    std::vector<LspDiagnostic> out;
    const ParsedTree           parsed(source);
    if (ts_node_is_null(parsed.root)) {
        return out;
    }

    const FileSymbolIndex symbol_idx = build_symbol_index(source, parsed.root);

    if (ts_node_has_error(parsed.root)) {
        constexpr size_t    kMaxSyntaxErrors = 32;
        std::vector<TSNode> stack;
        stack.push_back(parsed.root);

        while (!stack.empty() && out.size() < kMaxSyntaxErrors) {
            TSNode cur = stack.back();
            stack.pop_back();
            if (ts_node_is_null(cur) || !ts_node_has_error(cur)) {
                continue;
            }

            if (ts_node_is_missing(cur)) {
                out.push_back(LspDiagnostic{
                    .range    = ts_points_to_lsp_range(source, ts_node_start_point(cur), ts_node_end_point(cur)),
                    .severity = 1,
                    .source   = "axiom",
                    .message  = std::string("Syntax error: expected ") + ts_node_type(cur),
                });
                continue;
            }

            if (ts_node_is_error(cur)) {
                std::string snippet(node_text(source, cur));
                for (size_t k = 0; k < snippet.size(); ++k) {
                    if (snippet[k] == '\n' || snippet[k] == '\r' || snippet[k] == '\t') {
                        snippet[k] = ' ';
                    }
                }
                while (!snippet.empty() && snippet.front() == ' ') {
                    snippet.erase(snippet.begin());
                }
                while (!snippet.empty() && snippet.back() == ' ') {
                    snippet.pop_back();
                }
                constexpr size_t kMaxSnippet = 24;
                if (snippet.size() > kMaxSnippet) {
                    snippet.resize(kMaxSnippet);
                    snippet += "...";
                }

                std::string msg = snippet.empty()
                    ? std::string("Syntax error")
                    : ("Syntax error near '" + snippet + "'");

                TSNode parent = ts_node_parent(cur);
                if (!ts_node_is_null(parent)) {
                    const std::string_view ptype = ts_node_type(parent);
                    if (ptype != "source_file" && ptype != "block") {
                        msg += " in ";
                        msg += ptype;
                    }
                }

                out.push_back(LspDiagnostic{
                    .range    = ts_points_to_lsp_range(source, ts_node_start_point(cur), ts_node_end_point(cur)),
                    .severity = 1,
                    .source   = "axiom",
                    .message  = std::move(msg),
                });
                continue;
            }

            const uint32_t n = ts_node_child_count(cur);
            for (uint32_t i = n; i > 0; --i) {
                TSNode child = ts_node_child(cur, i - 1U);
                if (ts_node_has_error(child)) {
                    stack.push_back(child);
                }
            }
        }
        return out;
    }

    StringInterner        interner;
    ComponentRegistry_DOD comp_reg;
#if defined(AXIOM_HAS_PRIVATE_CORE)
    populate_component_registry(symbol_idx, interner, comp_reg);
#endif

    Analyzer analyzer(source, interner);
    analyzer.analyze_root(parsed.root);

    TypeRegistry type_reg(interner);
    TypeChecker  checker(source,
                         analyzer.get_functions(),
                         type_reg,
                         interner,
                         comp_reg,
                         analyzer.get_entities(),
                         analyzer.get_entity_registry(),
                         analyzer.get_structs(),
                         analyzer.get_error_decls());
    (void)checker.check_all();

    const auto& errors = checker.get_errors();
    out.reserve(errors.size());
    for (size_t i = 0; i < errors.size(); ++i) {
        const auto& err = errors[i];
        SourceLocation loc = err.location;
        if (!loc.is_valid() && is_valid(err.function_name_id)) {
            const std::string_view fname = interner.GetString(err.function_name_id);
            for (size_t f = 0; f < symbol_idx.functions.size(); ++f) {
                if (symbol_idx.functions[f].name == fname) {
                    loc = symbol_idx.functions[f].name_location;
                    break;
                }
            }
        }
        out.push_back(LspDiagnostic{
            .range    = source_location_to_lsp_range(source, loc),
            .severity = 1,
            .source   = "axiom",
            .message  = err.message,
        });
    }

    return out;
}

std::vector<LspCompletionItem> LanguageService::complete(std::string_view source,
                                                         uint32_t         line0,
                                                         uint32_t         character0) {
    std::vector<LspCompletionItem> items;
    const ParsedTree               parsed(source);
    const FileSymbolIndex          symbol_idx = build_symbol_index(source, parsed.root);
    const uint32_t                 cursor     = lsp_pos_to_byte_offset(source, line0, character0);

    size_t ident_start = cursor;
    while (ident_start > 0 && is_ident_char(source[ident_start - 1U])) {
        --ident_start;
    }
    const std::string_view prefix = source.substr(ident_start, cursor - ident_start);

    std::unordered_set<std::string> seen;
    auto push_item = [&](std::string label, uint32_t kind, std::string detail, std::string sort_prefix) {
        if (!istarts_with(label, prefix)) {
            return;
        }
        if (!seen.insert(label).second) {
            return;
        }
        std::string sort_text = sort_prefix + label;
        items.push_back(LspCompletionItem{
            .label     = std::move(label),
            .kind      = kind,
            .detail    = std::move(detail),
            .sort_text = std::move(sort_text),
        });
    };

    // 1. Member completion: Obj.<prefix>
    if (ident_start > 0 && source[ident_start - 1U] == '.') {
        size_t obj_end   = ident_start - 1U;
        size_t obj_start = obj_end;
        while (obj_start > 0 && is_ident_char(source[obj_start - 1U])) {
            --obj_start;
        }
        const std::string_view obj_name = source.substr(obj_start, obj_end - obj_start);
        if (const LspComponentInfo* comp = find_component_by_name(symbol_idx, obj_name)) {
            for (size_t i = 0; i < comp->fields.size(); ++i) {
                push_item(comp->fields[i].name, kKindField, comp->fields[i].type, "0_");
            }
        }
        return items;
    }

    // Look back over whitespace before `prefix` to detect `forEach <E>`, `spawn <E>`, `: <T>`, `-> <T>`.
    size_t ws_end = ident_start;
    while (ws_end > 0 && (source[ws_end - 1U] == ' ' || source[ws_end - 1U] == '\t')) {
        --ws_end;
    }

    // 2. Type context: `:` or `->`
    const bool after_colon = (ws_end > 0 && source[ws_end - 1U] == ':');
    const bool after_arrow = (ws_end >= 2 && source[ws_end - 2U] == '-' && source[ws_end - 1U] == '>');
    if (after_colon || after_arrow) {
        for (size_t i = 0; i < std::size(kPrimitiveTypes); ++i) {
            push_item(std::string(kPrimitiveTypes[i]), kKindTypeParameter, "builtin type", "0_");
        }
        if (after_arrow) {
            push_item("void", kKindTypeParameter, "builtin type", "0_");
        }
        for (size_t i = 0; i < symbol_idx.components.size(); ++i) {
            push_item(symbol_idx.components[i].name, kKindStruct, "component", "1_");
        }
        for (size_t i = 0; i < symbol_idx.entities.size(); ++i) {
            push_item(symbol_idx.entities[i].name, kKindStruct, "entity", "1_");
        }
        return items;
    }

    // 3. Entity context: `forEach ` or `spawn `
    size_t prev_start = ws_end;
    while (prev_start > 0 && is_ident_char(source[prev_start - 1U])) {
        --prev_start;
    }
    const std::string_view prev_word = source.substr(prev_start, ws_end - prev_start);
    if (prev_word == "forEach" || prev_word == "spawn") {
        for (size_t i = 0; i < symbol_idx.entities.size(); ++i) {
            push_item(symbol_idx.entities[i].name, kKindStruct, "entity", "0_");
        }
        return items;
    }

    // 4. General expression / statement context
    if (const LspFunctionInfo* fn = find_enclosing_function(symbol_idx, cursor)) {
        for (size_t i = 0; i < fn->locals.size(); ++i) {
            const auto& v = fn->locals[i];
            if (v.decl_byte <= cursor && cursor >= v.scope_start && cursor <= v.scope_end) {
                std::string detail = v.is_mutable ? "var" : "val";
                if (!v.type.empty()) {
                    detail += " " + v.name + ": " + v.type;
                }
                push_item(v.name, kKindVariable, std::move(detail), "0_");
            }
        }
        for (size_t i = 0; i < fn->params.size(); ++i) {
            push_item(fn->params[i].name, kKindVariable, "param: " + fn->params[i].type, "0_");
        }
    }

    if (const LspEntityInfo* ent = find_innermost_foreach_entity(symbol_idx, cursor)) {
        for (size_t i = 0; i < ent->own_fields.size(); ++i) {
            push_item(ent->own_fields[i].name,
                      kKindField,
                      ent->own_fields[i].type + " (" + ent->name + ")",
                      "1_");
        }
        for (size_t i = 0; i < ent->components.size(); ++i) {
            push_item(ent->components[i], kKindStruct, "component (" + ent->name + ")", "1_");
        }
    }

    for (size_t i = 0; i < symbol_idx.functions.size(); ++i) {
        push_item(symbol_idx.functions[i].name, kKindFunction, format_fn_signature(symbol_idx.functions[i]), "2_");
    }

    for (size_t i = 0; i < std::size(kBuiltinFns); ++i) {
        push_item(std::string(kBuiltinFns[i].name), kKindFunction, format_builtin_signature(kBuiltinFns[i]), "2_");
    }

    for (size_t i = 0; i < symbol_idx.components.size(); ++i) {
        push_item(symbol_idx.components[i].name, kKindStruct, "component", "3_");
    }
    for (size_t i = 0; i < symbol_idx.entities.size(); ++i) {
        push_item(symbol_idx.entities[i].name, kKindStruct, "entity", "3_");
    }

    for (size_t i = 0; i < std::size(kKeywords); ++i) {
        push_item(std::string(kKeywords[i]), kKindKeyword, "keyword", "4_");
    }
    for (size_t i = 0; i < std::size(kPrimitiveTypes); ++i) {
        push_item(std::string(kPrimitiveTypes[i]), kKindTypeParameter, "builtin type", "4_");
    }

    return items;
}

std::optional<LspHover> LanguageService::hover(std::string_view source,
                                               uint32_t         line0,
                                               uint32_t         character0) {
    const uint32_t cursor = lsp_pos_to_byte_offset(source, line0, character0);
    if (source.empty()) {
        return std::nullopt;
    }

    size_t probe = cursor;
    if (probe >= source.size() || !is_ident_char(source[probe])) {
        if (probe > 0 && is_ident_char(source[probe - 1U])) {
            --probe;
        } else {
            return std::nullopt;
        }
    }

    size_t word_start = probe;
    while (word_start > 0 && is_ident_char(source[word_start - 1U])) {
        --word_start;
    }
    size_t word_end = probe + 1U;
    while (word_end < source.size() && is_ident_char(source[word_end])) {
        ++word_end;
    }
    const std::string_view word = source.substr(word_start, word_end - word_start);
    if (word.empty()) {
        return std::nullopt;
    }

    const ParsedTree      parsed(source);
    const FileSymbolIndex symbol_idx = build_symbol_index(source, parsed.root);
    const LspRange        word_range{
        .start = byte_offset_to_lsp_pos(source, static_cast<uint32_t>(word_start)),
        .end   = byte_offset_to_lsp_pos(source, static_cast<uint32_t>(word_end)),
    };

    // Check member hover `Comp.field`
    if (word_start > 0 && source[word_start - 1U] == '.') {
        size_t obj_end   = word_start - 1U;
        size_t obj_start = obj_end;
        while (obj_start > 0 && is_ident_char(source[obj_start - 1U])) {
            --obj_start;
        }
        const std::string_view obj_name = source.substr(obj_start, obj_end - obj_start);
        if (const LspComponentInfo* comp = find_component_by_name(symbol_idx, obj_name)) {
            for (size_t i = 0; i < comp->fields.size(); ++i) {
                if (comp->fields[i].name == word) {
                    return LspHover{
                        .markdown = std::string("```axiom\n") + comp->name + "." + comp->fields[i].name + ": " +
                                    comp->fields[i].type + "\n```",
                        .range    = word_range,
                    };
                }
            }
        }
        return std::nullopt;
    }

    if (const LspFunctionInfo* fn = find_enclosing_function(symbol_idx, static_cast<uint32_t>(word_start))) {
        for (size_t i = 0; i < fn->locals.size(); ++i) {
            const auto& v = fn->locals[i];
            if (v.name == word && v.decl_byte <= word_start && word_start >= v.scope_start && word_start <= v.scope_end) {
                std::string text = std::string(v.is_mutable ? "var " : "val ") + v.name;
                if (!v.type.empty()) {
                    text += ": " + v.type;
                }
                return LspHover{ .markdown = "```axiom\n" + text + "\n```", .range = word_range };
            }
        }
        for (size_t i = 0; i < fn->params.size(); ++i) {
            if (fn->params[i].name == word) {
                return LspHover{
                    .markdown = "```axiom\n" + fn->params[i].name + ": " + fn->params[i].type + "\n```",
                    .range    = word_range,
                };
            }
        }
    }

    if (const LspEntityInfo* ent = find_innermost_foreach_entity(symbol_idx, static_cast<uint32_t>(word_start))) {
        for (size_t i = 0; i < ent->own_fields.size(); ++i) {
            if (ent->own_fields[i].name == word) {
                return LspHover{
                    .markdown = "```axiom\n(" + ent->name + ") " + ent->own_fields[i].name + ": " +
                                ent->own_fields[i].type + "\n```",
                    .range    = word_range,
                };
            }
        }
    }

    if (const LspComponentInfo* comp = find_component_by_name(symbol_idx, word)) {
        std::string code = "component " + comp->name + " {\n";
        for (size_t i = 0; i < comp->fields.size(); ++i) {
            code += "    " + comp->fields[i].name + ": " + comp->fields[i].type + ",\n";
        }
        code += "}";
        return LspHover{ .markdown = "```axiom\n" + code + "\n```", .range = word_range };
    }

    for (size_t i = 0; i < symbol_idx.entities.size(); ++i) {
        if (symbol_idx.entities[i].name == word) {
            const auto& ent  = symbol_idx.entities[i];
            std::string code = "entity " + ent.name + " {\n";
            for (size_t c = 0; c < ent.components.size(); ++c) {
                code += "    " + ent.components[c] + ",\n";
            }
            for (size_t f = 0; f < ent.own_fields.size(); ++f) {
                code += "    " + ent.own_fields[f].name + ": " + ent.own_fields[f].type + ",\n";
            }
            code += "}";
            return LspHover{ .markdown = "```axiom\n" + code + "\n```", .range = word_range };
        }
    }

    for (size_t i = 0; i < symbol_idx.functions.size(); ++i) {
        if (symbol_idx.functions[i].name == word) {
            return LspHover{
                .markdown = "```axiom\n" + format_fn_signature(symbol_idx.functions[i]) + "\n```",
                .range    = word_range,
            };
        }
    }

    for (size_t i = 0; i < std::size(kBuiltinFns); ++i) {
        if (kBuiltinFns[i].name == word) {
            return LspHover{ .markdown = "```axiom\n" + format_builtin_signature(kBuiltinFns[i]) + "\n```", .range = word_range };
        }
    }

    return std::nullopt;
}

}  // namespace axiom::lsp
