/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include <algorithm>
#include <sstream>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include "axiom/lsp/json.h"
#include "axiom/lsp/language_service.h"
#include "axiom/lsp/server.h"
#include "axiom/lsp/transport.h"

namespace axiom::lsp {
namespace {

[[nodiscard]] bool has_completion_label(const std::vector<LspCompletionItem>& items, std::string_view label) {
    for (size_t i = 0; i < items.size(); ++i) {
        if (items[i].label == label) {
            return true;
        }
    }
    return false;
}

TEST(LspJsonTest, RoundTripAndEscaping) {
    JsonValue obj = JsonValue::make_object();
    obj.set("jsonrpc", JsonValue::make_string("2.0"));
    obj.set("id", JsonValue::make_int(7));
    obj.set("ok", JsonValue::make_bool(true));
    obj.set("none", JsonValue::make_null());

    JsonValue arr = JsonValue::make_array();
    arr.push_back(JsonValue::make_string("hello\n\"world\"\\日本語"));
    arr.push_back(JsonValue::make_double(12.5));
    obj.set("items", std::move(arr));

    const std::string encoded = dump_json(obj);
    JsonValue         decoded;
    ASSERT_TRUE(parse_json(encoded, decoded));
    ASSERT_EQ(decoded.kind, JsonKind::Object);
    ASSERT_NE(decoded.find("jsonrpc"), nullptr);
    EXPECT_EQ(decoded.find("jsonrpc")->as_string(), "2.0");
    EXPECT_EQ(decoded.find("id")->as_int(), 7);
    EXPECT_TRUE(decoded.find("ok")->bool_val);
    EXPECT_EQ(decoded.find("none")->kind, JsonKind::Null);
    const JsonValue* items = decoded.find("items");
    ASSERT_NE(items, nullptr);
    ASSERT_EQ(items->arr_val.size(), 2U);
    EXPECT_EQ(items->arr_val[0].as_string(), "hello\n\"world\"\\日本語");
    EXPECT_DOUBLE_EQ(items->arr_val[1].double_val, 12.5);
}

TEST(LspJsonTest, EscapedUnicodeAndDepthLimit) {
    JsonValue str_val;
    ASSERT_TRUE(parse_json(R"("\u3042\u0041")", str_val));
    EXPECT_EQ(str_val.as_string(), "あA");

    std::string deep_open(128, '[');
    std::string deep_close(128, ']');
    JsonValue   rejected;
    EXPECT_FALSE(parse_json(deep_open + deep_close, rejected));
}

TEST(LspTransportTest, FrameRoundTripAndCaseInsensitiveHeader) {
    std::ostringstream out;
    write_lsp_message(out, R"({"jsonrpc":"2.0","id":1})");

    std::istringstream in(out.str());
    std::string        body;
    ASSERT_TRUE(read_lsp_message(in, body));
    EXPECT_EQ(body, R"({"jsonrpc":"2.0","id":1})");

    std::istringstream lower_in("content-length: 2\r\nX-Extra: foo\r\n\r\n{}");
    ASSERT_TRUE(read_lsp_message(lower_in, body));
    EXPECT_EQ(body, "{}");

    std::istringstream truncated("Content-Length: 100\r\n\r\nabc");
    EXPECT_FALSE(read_lsp_message(truncated, body));
}

TEST(LspLanguageServiceTest, DiagnosticsValidSyntaxAndTypeErrors) {
    constexpr std::string_view valid_scalar_src = R"(
        fun add(a: i32, b: i32) -> i32 {
            return a + b;
        }
        fun main() -> i32 {
            val total = add(10, 20);
            print_i32(total);
            return 0;
        }
    )";
    EXPECT_TRUE(LanguageService::analyze_diagnostics(valid_scalar_src).empty());

#if defined(AXIOM_HAS_PRIVATE_CORE)
    constexpr std::string_view valid_ecs_src = R"(
        component Position {
            x: f32,
        }
        entity Monster {
            Position,
            hp: i32,
        }
        fun main() -> i32 {
            spawn Monster { Position.x = 1.0, hp = 10 };
            forEach Monster where hp > 0 {
                Position.x += 2.0;
            }
            return 0;
        }
    )";
    EXPECT_TRUE(LanguageService::analyze_diagnostics(valid_ecs_src).empty());
#endif

    constexpr std::string_view type_err_src = R"(fun main() -> i32 {
    /* 日本語 */ val x: i32 = 3.14;
    return 0;
})";
    const auto type_diags = LanguageService::analyze_diagnostics(type_err_src);
    ASSERT_FALSE(type_diags.empty());

    constexpr std::string_view syntax_err_src = R"(fun main() -> i32 {
    val x = ;
    return 0;
})";
    const auto syntax_diags = LanguageService::analyze_diagnostics(syntax_err_src);
    ASSERT_FALSE(syntax_diags.empty());
    EXPECT_EQ(syntax_diags[0].range.start.line, 1U);

    // Top-level inferred var without explicit type must not crash
    constexpr std::string_view top_var_src = "val top = 10;\nfun main() -> i32 { return 0; }\n";
    EXPECT_TRUE(LanguageService::analyze_diagnostics(top_var_src).empty());
}

TEST(LspLanguageServiceTest, CompletionAndHoverEcsAware) {
    constexpr std::string_view partial_member_src =
        "component Position {\n"
        "    x: f32,\n"
        "    y: f32,\n"
        "}\n"
        "entity Monster {\n"
        "    Position,\n"
        "    hp: i32,\n"
        "}\n"
        "fun update(dt: f32) -> void {\n"
        "    val factor = 2.0;\n"
        "    forEach Monster {\n"
        "        Position.\n"
        "    }\n"
        "}\n";
    // Line 11: "        Position." -> col 17
    const auto member_items = LanguageService::complete(partial_member_src, 11, 17);
    EXPECT_TRUE(has_completion_label(member_items, "x"));
    EXPECT_TRUE(has_completion_label(member_items, "y"));
    EXPECT_FALSE(has_completion_label(member_items, "fun"));

    constexpr std::string_view partial_entity_src =
        "entity Monster { hp: i32, }\n"
        "fun f() -> void {\n"
        "    forEach Mon\n"
        "}\n";
    const auto ent_items = LanguageService::complete(partial_entity_src, 2, 15);
    EXPECT_TRUE(has_completion_label(ent_items, "Monster"));

    constexpr std::string_view complete_src =
        "component Position {\n"
        "    x: f32,\n"
        "    y: f32,\n"
        "}\n"
        "entity Monster {\n"
        "    Position,\n"
        "    hp: i32,\n"
        "}\n"
        "fun update(dt: f32) -> void {\n"
        "    val factor: f32 = 2.0;\n"
        "    forEach Monster {\n"
        "        Position.x += factor;\n"
        "    }\n"
        "}\n";
    const auto body_items = LanguageService::complete(complete_src, 11, 8);
    EXPECT_TRUE(has_completion_label(body_items, "factor"));
    EXPECT_TRUE(has_completion_label(body_items, "dt"));
    EXPECT_TRUE(has_completion_label(body_items, "hp"));
    EXPECT_TRUE(has_completion_label(body_items, "Position"));
    EXPECT_TRUE(has_completion_label(body_items, "print_i32"));

    const auto hover_field = LanguageService::hover(complete_src, 11, 17); // 'x' in Position.x
    ASSERT_TRUE(hover_field.has_value());
    EXPECT_NE(hover_field->markdown.find("Position.x: f32"), std::string::npos);

    const auto hover_ent = LanguageService::hover(complete_src, 10, 14); // 'Monster'
    ASSERT_TRUE(hover_ent.has_value());
    EXPECT_NE(hover_ent->markdown.find("entity Monster"), std::string::npos);
}

TEST(LspServerTest, FullStdioSessionLifecycle) {
    auto frame = [](std::string_view payload) {
        std::ostringstream oss;
        write_lsp_message(oss, payload);
        return oss.str();
    };

    std::string stream_in;
    stream_in += frame(R"({"jsonrpc":"2.0","id":1,"method":"initialize","params":{}})");
    stream_in += frame(R"({"jsonrpc":"2.0","method":"initialized","params":{}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","method":"textDocument/didOpen","params":{"textDocument":{"uri":"file:///a.ax","languageId":"axiom","version":1,"text":"fun main() -> i32 { return false; }"}}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","method":"textDocument/didChange","params":{"textDocument":{"uri":"file:///a.ax","version":2},"contentChanges":[{"text":"component Pos { x: f32, }\nfun main() -> i32 {\n    val p: f32 = 1.0;\n    return 0;\n}"}]}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","method":"textDocument/didChange","params":{"textDocument":{"uri":"file:///a.ax","version":3},"contentChanges":[{"text":"component Pos { x: f32, }\nfun main() -> i32 {\n    Pos.x = 1.0;\n    return 0;\n}"}]}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","id":2,"method":"textDocument/completion","params":{"textDocument":{"uri":"file:///a.ax"},"position":{"line":2,"character":9}}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","id":3,"method":"unknown/request","params":{}})");
    stream_in += frame(
        R"({"jsonrpc":"2.0","method":"textDocument/didClose","params":{"textDocument":{"uri":"file:///a.ax"}}})");
    stream_in += frame(R"({"jsonrpc":"2.0","id":4,"method":"shutdown"})");
    stream_in += frame(R"({"jsonrpc":"2.0","method":"exit"})");

    std::istringstream in(stream_in);
    std::ostringstream out;
    LspServer          server;
    const int          rc = server.run(in, out);
    EXPECT_EQ(rc, 0);
    EXPECT_TRUE(server.should_exit());

    std::istringstream      resp_in(out.str());
    std::vector<JsonValue>  msgs;
    std::string             raw;
    while (read_lsp_message(resp_in, raw)) {
        JsonValue v;
        ASSERT_TRUE(parse_json(raw, v));
        msgs.push_back(std::move(v));
    }

    // 1: initialize, 2: didOpen diag, 3: didChange#2 diag, 4: didChange#3 diag, 5: completion, 6: unknown error, 7: didClose clear, 8: shutdown
    ASSERT_EQ(msgs.size(), 8U);
    EXPECT_EQ(msgs[0].find("id")->as_int(), 1);
    EXPECT_NE(msgs[0].find("result")->find("capabilities")->find("completionProvider"), nullptr);

    // didOpen reported error
    EXPECT_EQ(msgs[1].find("method")->as_string(), "textDocument/publishDiagnostics");
    EXPECT_FALSE(msgs[1].find("params")->find("diagnostics")->arr_val.empty());

    // didChange#2 cleared error
    EXPECT_EQ(msgs[2].find("method")->as_string(), "textDocument/publishDiagnostics");
    EXPECT_TRUE(msgs[2].find("params")->find("diagnostics")->arr_val.empty());

    // completion on line 2 col 9 ("Pos.x")
    const JsonValue* comp_items = msgs[4].find("result")->find("items");
    ASSERT_NE(comp_items, nullptr);
    ASSERT_EQ(comp_items->arr_val.size(), 1U);
    EXPECT_EQ(comp_items->arr_val[0].find("label")->as_string(), "x");

    // unknown method returns -32601
    EXPECT_EQ(msgs[5].find("id")->as_int(), 3);
    EXPECT_EQ(msgs[5].find("error")->find("code")->as_int(), -32601);

    // didClose emits empty diagnostics
    EXPECT_EQ(msgs[6].find("method")->as_string(), "textDocument/publishDiagnostics");
    EXPECT_TRUE(msgs[6].find("params")->find("diagnostics")->arr_val.empty());

    // shutdown ack
    EXPECT_EQ(msgs[7].find("id")->as_int(), 4);
    EXPECT_EQ(msgs[7].find("result")->kind, JsonKind::Null);
}

TEST(LspDiagnosticsTest, AcceptsShortPrimitiveTypesAndVoidReturn) {
    constexpr std::string_view src = R"(
        component Position { x: f32, y: f32, }
        entity Monster { Position, hp: i32, is_active: bool, }
        pub fun step(dt: f32, tick: i32) -> void {
            forEach Monster where is_active {
                Position.x += dt;
                if tick % 2 == 0 {
                    hp -= 10;
                }
            }
        }
        fun main() -> i32 {
            spawn Monster { Position.x = 1.0, Position.y = 2.0, hp = 50, is_active = true };
            step(1.0, 2);
            return 0;
        }
    )";
    const auto diags = LanguageService::analyze_diagnostics(src);
    EXPECT_TRUE(diags.empty());
}

TEST(LspDiagnosticsTest, ReportsContextualSyntaxErrorAndForKeyword) {
    constexpr std::string_view bad_src = "fun main() -> i32 {\n    for i < 4 {\n    }\n    return 0;\n}\n";
    const auto                   diags   = LanguageService::analyze_diagnostics(bad_src);
    ASSERT_FALSE(diags.empty());
    EXPECT_NE(diags[0].message.find("Syntax error near"), std::string::npos);

    constexpr std::string_view valid_src = "fun main() -> i32 {\n    \n    return 0;\n}\n";
    const auto                   items     = LanguageService::complete(valid_src, 1, 4);
    EXPECT_TRUE(has_completion_label(items, "for"));
}

}  // namespace
}  // namespace axiom::lsp
