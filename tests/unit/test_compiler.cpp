/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/syntax/analyzer.h"
#include "axiom/base/registry.h"
#include "axiom/sema/symbol_table.h"
#include "axiom/sema/type_system.h"
#include "axiom/sema/type_checker.h"

#include <gtest/gtest.h>

using namespace axiom;

void ParseAndAnalyze(std::string_view code, StringInterner& interner, VariableRegistry_DOD& var_reg, ComponentRegistry_DOD& comp_reg) {
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(
        parser,
        nullptr,
        code.data(),
        static_cast<uint32_t>(code.length())
    );

    TSNode root_node = ts_tree_root_node(tree);

    TreeSitterSymbols symbols;
    symbols.Initialize(tree_sitter_axiom());

    AnalyzeAST(root_node, code, interner, var_reg, comp_reg, symbols);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 1. 変数解析のテスト
TEST(AnalyzerTest, ParseVariable) {
    StringInterner interner;
    VariableRegistry_DOD var_reg;
    ComponentRegistry_DOD comp_reg;

    ParseAndAnalyze("val hp: i32 = 100;", interner, var_reg, comp_reg);

    // 抽出された変数が1つだけであることを保証
    ASSERT_EQ(var_reg.names.size(), 1);

    // 名前、型、初期値が正しくDODメモリに格納されていることを検証
    EXPECT_EQ(interner.GetString(var_reg.names[0]), "hp");
    EXPECT_EQ(interner.GetString(var_reg.types[0]), "i32");
    EXPECT_EQ(interner.GetString(var_reg.initial_values[0]), "100");
}

TEST(AnalyzerTest, ParseFunctionAndForEach) {
    // テスト用のNexaコード
    // 関数宣言と、その中にある forEach 文を定義
    const char* source = R"(
        pub fun update_monsters(delta_time: f32) {
            forEach Monster where is_active {
                Position.x = 1.0;
            }
        }
    )";

    // パーサーのセットアップ
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());
    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);


    // 1. ルート直下の最初のノードが `function_declaration` であることを確認
    TSNode func_node = ts_node_named_child(root_node, 0);
    ASSERT_FALSE(ts_node_is_null(func_node));
    EXPECT_STREQ(ts_node_type(func_node), "function_declaration");

    // 2. 関数の名前 (`name` フィールド) が "update_monsters" であるか確認
    TSNode func_name_node = ts_node_child_by_field_name(func_node, "name", 4);
    ASSERT_FALSE(ts_node_is_null(func_name_node));
    uint32_t name_start = ts_node_start_byte(func_name_node);
    uint32_t name_end = ts_node_end_byte(func_name_node);
    std::string func_name(source + name_start, name_end - name_start);
    EXPECT_EQ(func_name, "update_monsters");

    // 3. 関数のボディ (`block`) を取得
    TSNode body_node = ts_node_child_by_field_name(func_node, "body", 4);
    ASSERT_FALSE(ts_node_is_null(body_node));

    // 4. ボディの中の最初の文が `forEach_statement` であることを確認
    TSNode foreach_node = ts_node_named_child(body_node, 0);
    ASSERT_FALSE(ts_node_is_null(foreach_node));
    EXPECT_STREQ(ts_node_type(foreach_node), "forEach_statement");

    // 5. forEach のターゲット (`target` フィールド) が "Monster" であるか確認
    TSNode target_node = ts_node_child_by_field_name(foreach_node, "target", 6);
    ASSERT_FALSE(ts_node_is_null(target_node));
    uint32_t target_start = ts_node_start_byte(target_node);
    uint32_t target_end = ts_node_end_byte(target_node);
    std::string target_name(source + target_start, target_end - target_start);
    EXPECT_EQ(target_name, "Monster");

    // 6. forEach の条件 (`condition` フィールド) が "is_active" であるか確認
    TSNode condition_node = ts_node_child_by_field_name(foreach_node, "condition", 9);
    ASSERT_FALSE(ts_node_is_null(condition_node));
    uint32_t cond_start = ts_node_start_byte(condition_node);
    uint32_t cond_end = ts_node_end_byte(condition_node);
    std::string cond_name(source + cond_start, cond_end - cond_start);
    EXPECT_EQ(cond_name, "is_active");

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(AnalyzerTest, ExtractFunctionAndForEach) {
    // テスト用のNexaコード
    const char* source = R"(
        pub fun update_monsters(delta_time: f32) {
            forEach Monster where is_active {
                Position.x = 1.0;
            }
        }
    )";

    // 1. パーサーと Interner の準備
    axiom::StringInterner interner;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    uint32_t source_length = static_cast<uint32_t>(strlen(source));
    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, source_length);
    TSNode root_node = ts_tree_root_node(tree);

    char* tree_str = ts_node_string(root_node);
    std::cout << "\n==== AST DUMP ====\n" << tree_str << "\n==================\n" << std::endl;
    free(tree_str);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    const auto& functions = analyzer.get_functions();

    // 関数が1つだけ見つかっているか？
    ASSERT_EQ(functions.size(), 1);
    const auto& func = functions[0];

    // 関数の名前が "update_monsters" になっているか？
    // IDを Interner に渡して文字列に戻して確認する
    EXPECT_EQ(interner.GetString(func.name_id), "update_monsters");

    ASSERT_EQ(func.parameters.size(), 1);
    const auto& param = func.parameters[0];
    EXPECT_EQ(interner.GetString(param.name_id), "delta_time");
    EXPECT_EQ(interner.GetString(param.type_id), "f32");

    // forEach ループが1つ見つかっているか？
    ASSERT_EQ(func.for_each_loops.size(), 1);
    const auto& loop = func.for_each_loops[0];

    // ループの対象（ターゲット）が "Monster" か？
    EXPECT_EQ(interner.GetString(loop.target_entity_id), "Monster");

    // 条件（where）がちゃんと存在しているか？
    EXPECT_TRUE(loop.has_condition());

    // 条件の文字が "is_active" か？
    EXPECT_EQ(interner.GetString(loop.condition_id), "is_active");

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(AnalyzerTest, ExtractIfStatement) {
    const char* source = R"(
        fun check_status(is_alive: bool) {
            if is_alive {
                forEach Monster where is_active {
                    Position.x = 1.0;
                }
            }
        }
    )";

    axiom::StringInterner interner;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    const auto& functions = analyzer.get_functions();
    ASSERT_EQ(functions.size(), 1);
    const auto& func = functions[0];

    // if文が抽出できているか
    ASSERT_EQ(func.if_statements.size(), 1);
    EXPECT_EQ(interner.GetString(func.if_statements[0].condition_id), "is_alive");

    // ifブロック内のforEachも再帰的に拾えているか
    ASSERT_EQ(func.for_each_loops.size(), 1);
    EXPECT_EQ(interner.GetString(func.for_each_loops[0].target_entity_id), "Monster");

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(AnalyzerTest, ExtractWhileStatement) {
    const char* source = R"(
        pub fun wait_for_ready() {
            while is_waiting {
                if ready_flag {
                    is_waiting = 0;
                }
            }
        }
    )";

    axiom::StringInterner interner;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    const auto& functions = analyzer.get_functions();
    ASSERT_EQ(functions.size(), 1);
    const auto& func = functions[0];

    // whileループが抽出できているか
    ASSERT_EQ(func.while_loops.size(), 1);
    EXPECT_EQ(interner.GetString(func.while_loops[0].condition_id), "is_waiting");

    // whileの中のif文も再帰的に拾えているか
    ASSERT_EQ(func.if_statements.size(), 1);
    EXPECT_EQ(interner.GetString(func.if_statements[0].condition_id), "ready_flag");

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(AnalyzerTest, ExtractVariableDeclaration) {
    const char* source = R"(
        pub fun setup_player() {
            val max_health: f32 = 100.0;
            var current_state = 1;
        }
    )";

    axiom::StringInterner interner;
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    const auto& functions = analyzer.get_functions();
    ASSERT_EQ(functions.size(), 1);
    const auto& func = functions[0];

    // 変数が2つ抽出できているか
    ASSERT_EQ(func.variables.size(), 2);

    // 1つ目: val max_health: f32 = 100.0;
    const auto& var1 = func.variables[0];
    EXPECT_EQ(interner.GetString(var1.name_id), "max_health");
    EXPECT_TRUE(var1.has_explicit_type());
    EXPECT_EQ(interner.GetString(var1.type_id), "f32");
    EXPECT_FALSE(var1.is_mutable);
    EXPECT_FALSE(ts_node_is_null(var1.value_node));

    // 2つ目: var current_state = 1;
    const auto& var2 = func.variables[1];
    EXPECT_EQ(interner.GetString(var2.name_id), "current_state");
    EXPECT_FALSE(var2.has_explicit_type()); // 型指定がない
    EXPECT_TRUE(var2.is_mutable);
    EXPECT_FALSE(ts_node_is_null(var2.value_node));

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(TypeSystemTest, BuiltinTypeRegistration) {
    axiom::StringInterner interner;
    axiom::TypeRegistry type_registry(interner);

    // f32 や bool という文字列をIDに変換してみる
    axiom::StringID float32_id = interner.Intern("f32");
    axiom::StringID bool_id = interner.Intern("bool");
    axiom::StringID unknown_id = interner.Intern("Monster"); // 組み込み型ではない適当な名前

    // TypeRegistryが正しくIDを保持し、組み込み型として判定できるか確認
    EXPECT_TRUE(type_registry.is_builtin(float32_id));
    EXPECT_TRUE(type_registry.is_builtin(bool_id));

    // ユーザー定義の型は組み込み型ではないと判定されるか確認
    EXPECT_FALSE(type_registry.is_builtin(unknown_id));

    // ゲッター経由で取得したIDが一致するか確認
    EXPECT_EQ(type_registry.get_float32(), float32_id);
    EXPECT_EQ(type_registry.get_bool(), bool_id);
}

TEST(SymbolTableTest, BasicDeclarationAndLookup) {
    axiom::StringInterner interner;
    axiom::SymbolTable table;

    axiom::StringID var_x = interner.Intern("x");
    axiom::StringID type_i32 = interner.Intern("i32");

    // 未定義の変数は検索失敗する
    EXPECT_EQ(table.lookup(var_x), axiom::kInvalidStringID);

    // 変数登録と検索
    EXPECT_TRUE(table.declare(var_x, type_i32, /*is_mutable=*/false));
    EXPECT_EQ(table.lookup(var_x), type_i32);

    // 同一スコープでの同名定義は弾かれる
    EXPECT_FALSE(table.declare(var_x, type_i32, /*is_mutable=*/true));
}

TEST(SymbolTableTest, ScopeNestingAndShadowing) {
    axiom::StringInterner interner;
    axiom::SymbolTable table;

    axiom::StringID var_x = interner.Intern("x");
    axiom::StringID var_y = interner.Intern("y");
    axiom::StringID type_i32 = interner.Intern("i32");
    axiom::StringID type_f32 = interner.Intern("f32");

    // グローバル / 最外周スコープ
    EXPECT_TRUE(table.declare(var_x, type_i32, false));

    // 内側スコープへ突入
    table.enter_scope();
    {
        EXPECT_TRUE(table.declare(var_y, type_f32, true));
        // 外側の変数は内側からも見える
        EXPECT_EQ(table.lookup(var_x), type_i32);
        EXPECT_EQ(table.lookup(var_y), type_f32);

        // 別スコープであれば同名変数を定義可能（シャドウイング）
        EXPECT_TRUE(table.declare(var_x, type_f32, false));
        // 内側では新しい型（f32）で解決される
        EXPECT_EQ(table.lookup(var_x), type_f32);
    }
    // 内側スコープを脱出
    table.exit_scope();

    // 脱出後は外側の型（i32）に復帰している
    EXPECT_EQ(table.lookup(var_x), type_i32);
    // 内側で定義された y は消滅している
    EXPECT_EQ(table.lookup(var_y), axiom::kInvalidStringID);
}

TEST(SymbolTableTest, RedundantExitScopeSafety) {
    axiom::SymbolTable table;

    // スコープが空の状態で exit_scope を呼んでもクラッシュしない
    EXPECT_NO_THROW(table.exit_scope());
}

#include "axiom/sema/type_checker.h"

// 1. 正常な関数のテスト（正しい戻り値と引数）
TEST(TypeCheckerTest, ValidFunctionSignature) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    // 手動で正しい関数のデータを作る
    axiom::FunctionInfo func;
    func.name_id = interner.Intern("valid_func");
    func.return_type_id = registry.get_int32(); // 組み込み型 i32

    axiom::ParameterInfo p1;
    p1.name_id = interner.Intern("x");
    p1.type_id = registry.get_float32(); // 組み込み型 f32
    func.parameters.push_back(p1);

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    // エラーがなく、true が返るはず
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());
}

// 2. 未定義の戻り値のテスト
TEST(TypeCheckerTest, InvalidReturnType) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    axiom::FunctionInfo func;
    func.name_id = interner.Intern("bad_return");
    func.return_type_id = interner.Intern("UnknownType"); // 存在しない型

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    // エラーが発生し、false が返るはず
    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);

    // メッセージに "Unknown return type" が含まれているか確認
    EXPECT_NE(checker.get_errors()[0].message.find("Unknown return type"), std::string::npos);
    // 先ほど追加した interner_ のおかげで関数名が含まれているかも確認
    EXPECT_NE(checker.get_errors()[0].message.find("bad_return"), std::string::npos);
}

// 3. 未定義の引数 ＆ 引数の名前被りテスト
TEST(TypeCheckerTest, InvalidAndDuplicateParameters) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    axiom::FunctionInfo func;
    func.name_id = interner.Intern("bad_params");
    func.return_type_id = registry.get_int32();

    // 1つ目の引数: 型が存在しない
    axiom::ParameterInfo p1;
    p1.name_id = interner.Intern("x");
    p1.type_id = interner.Intern("UnknownParamType");

    // 2つ目の引数: 型は正しいが、名前 'x' が1つ目と被っている
    axiom::ParameterInfo p2;
    p2.name_id = interner.Intern("x");
    p2.type_id = registry.get_int32();

    func.parameters.push_back(p1);
    func.parameters.push_back(p2);

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    EXPECT_FALSE(checker.check_all());
    // エラーが2つ（型不明 ＋ 名前被り）出ているはず
    ASSERT_EQ(checker.get_errors().size(), 2);
    EXPECT_NE(checker.get_errors()[0].message.find("Unknown parameter type"), std::string::npos);
    EXPECT_NE(checker.get_errors()[1].message.find("Duplicate parameter name"), std::string::npos);
}

// 4. 関数内のローカル変数宣言のテスト
TEST(TypeCheckerTest, VariableDeclarations) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    axiom::FunctionInfo func;
    func.name_id = interner.Intern("test_vars");
    func.return_type_id = registry.get_int32();

    // 変数1: 正しい型 (f32)
    axiom::VariableInfo v1;
    v1.name_id = interner.Intern("health");
    v1.type_id = registry.get_float32();
    v1.is_mutable = true;

    // 変数2: 存在しない型
    axiom::VariableInfo v2;
    v2.name_id = interner.Intern("magic");
    v2.type_id = interner.Intern("UnknownType");
    v2.is_mutable = false;

    // 変数3: 名前が変数1と被っている (health)
    axiom::VariableInfo v3;
    v3.name_id = interner.Intern("health");
    v3.type_id = registry.get_int32();
    v3.is_mutable = false;

    func.variables.push_back(v1);
    func.variables.push_back(v2);
    func.variables.push_back(v3);

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    EXPECT_FALSE(checker.check_all());

    // エラーは2つ（v2の型不明、v3の名前被り）出るはず
    ASSERT_EQ(checker.get_errors().size(), 2);
    EXPECT_NE(checker.get_errors()[0].message.find("Unknown variable type"), std::string::npos);
    EXPECT_NE(checker.get_errors()[1].message.find("Duplicate variable name"), std::string::npos);
}

// 5. If文とWhile文の条件式テスト
TEST(TypeCheckerTest, IfAndWhileConditions) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    axiom::FunctionInfo func;
    func.name_id = interner.Intern("test_conds");
    func.return_type_id = registry.get_int32();

    // スコープに bool 型の変数 "is_active" と i32 型の "count" を登録（今回は引数として）
    axiom::ParameterInfo p1{ interner.Intern("is_active"), registry.get_bool() };
    axiom::ParameterInfo p2{ interner.Intern("count"), registry.get_int32() };
    func.parameters.push_back(p1);
    func.parameters.push_back(p2);

    // 1. If文: 条件が i32 型 (count) -> エラーになるはず
    axiom::IfInfo if_bad{ interner.Intern("count") };
    func.if_statements.push_back(if_bad);

    // 2. While文: 条件が bool 型 (is_active) -> 正常
    axiom::WhileInfo while_ok{ interner.Intern("is_active") };
    func.while_loops.push_back(while_ok);

    // 3. While文: 条件が存在しない変数 (unknown) -> エラーになるはず
    axiom::WhileInfo while_bad{ interner.Intern("unknown") };
    func.while_loops.push_back(while_bad);

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    EXPECT_FALSE(checker.check_all());

    // エラーは2つ（Ifの型違い、Whileの未定義変数）出るはず
    ASSERT_EQ(checker.get_errors().size(), 2);
    EXPECT_NE(checker.get_errors()[0].message.find("If condition must be bool"), std::string::npos);
    EXPECT_NE(checker.get_errors()[1].message.find("Undefined variable in while condition"), std::string::npos);
}

// 6. ForEachループのテスト
TEST(TypeCheckerTest, ForEachLoops) {
    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    axiom::StringID valid_entity_id = interner.Intern("string");

    axiom::FunctionInfo func;
    func.name_id = interner.Intern("test_foreach");
    func.return_type_id = registry.get_int32();

    // スコープに bool 型の "is_alive" と i32 型の "hp" を登録
    func.parameters.push_back({ interner.Intern("is_alive"), registry.get_bool() });
    func.parameters.push_back({ interner.Intern("hp"), registry.get_int32() });

    // 1. 正常なForEach: 対象が存在し(string)、条件が bool (is_alive)
    axiom::ForEachInfo loop_ok;
    loop_ok.target_entity_id = valid_entity_id;
    loop_ok.condition_id = interner.Intern("is_alive");
    func.for_each_loops.push_back(loop_ok);

    // 2. エラー: 存在しない対象エンティティ ("Ghost")
    axiom::ForEachInfo loop_bad_target;
    loop_bad_target.target_entity_id = interner.Intern("Ghost");
    loop_bad_target.condition_id = axiom::kInvalidStringID; // 条件なし
    func.for_each_loops.push_back(loop_bad_target);

    // 3. エラー: 条件が bool ではない ("hp")
    axiom::ForEachInfo loop_bad_cond;
    loop_bad_cond.target_entity_id = valid_entity_id;
    loop_bad_cond.condition_id = interner.Intern("hp");
    func.for_each_loops.push_back(loop_bad_cond);

    std::vector<axiom::FunctionInfo> funcs = { func };
    axiom::TypeChecker checker(funcs, registry, interner);

    EXPECT_FALSE(checker.check_all());

    // エラーは2つ（存在しないエンティティ、条件の型違い）出るはず
    ASSERT_EQ(checker.get_errors().size(), 2);
    EXPECT_NE(checker.get_errors()[0].message.find("Unknown target entity in forEach"), std::string::npos);
    EXPECT_NE(checker.get_errors()[1].message.find("forEach condition must be bool"), std::string::npos);
}

TEST(TypeCheckerTest, ExpressionEvaluationValid) {
    const char* source = R"(
        fun calc_test() -> void {
            val a = 10;
            val b = 20;
            val c = a + b;
            val flag = a < b;
            val is_ok = not flag;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    // エラーがなく、成功することを確認
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 8. 二項演算での型不一致（暗黙キャスト禁止）のテスト
TEST(TypeCheckerTest, ExpressionEvaluationTypeMismatch) {
    const char* source = R"(
        fun bad_calc() -> void {
            val a: i32 = 10;
            val b: f32 = 1.5;
            val c = a + b;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Type mismatch in arithmetic operation"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 9. 明示された型と初期値の型不一致テスト
TEST(TypeCheckerTest, ExpressionEvaluationAnnotationMismatch) {
    const char* source = R"(
        fun bad_annotation() -> void {
            val x: i32 = 3.14;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Variable type annotation does not match initial value type"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 10. 論理演算および単項演算の型不一致テスト
TEST(TypeCheckerTest, ExpressionEvaluationLogicalErrors) {
    const char* source = R"(
        fun bad_logic() -> void {
            val num = 10;
            val bad_not = not num;
            val bad_and = true && 20;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 2);
    EXPECT_NE(checker.get_errors()[0].message.find("Operand of 'not' must be bool"), std::string::npos);
    EXPECT_NE(checker.get_errors()[1].message.find("Operands of '&&' / '||' must be bool"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 11. 代入文の正常系テスト（var 変数への代入）
TEST(TypeCheckerTest, AssignmentValid) {
    const char* source = R"(
        fun test_valid_assign() -> void {
            var count = 0;
            count = 10;
            var flag = false;
            flag = true;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 12. 代入文の不変性違反テスト（val 変数への再代入エラー）
TEST(TypeCheckerTest, AssignmentImmutableError) {
    const char* source = R"(
        fun test_immutable_assign() -> void {
            val speed = 100;
            speed = 200;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Cannot assign to immutable variable"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 13. 代入文の型不一致テスト（異なる型の代入エラー）
TEST(TypeCheckerTest, AssignmentTypeMismatchError) {
    const char* source = R"(
        fun test_type_mismatch() -> void {
            var hp: i32 = 100;
            hp = 3.14;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Type mismatch in assignment"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 14. 代入文の未定義変数テスト（宣言されていない変数への代入エラー）
TEST(TypeCheckerTest, AssignmentUndefinedVariableError) {
    const char* source = R"(
        fun test_undefined_assign() -> void {
            unknown_var = 10;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Undefined variable"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 15. return 文の正常系テスト（正しい型を返す & void関数での空return）
TEST(TypeCheckerTest, ReturnValid) {
    const char* source = R"(
        fun add(a: i32, b: i32) -> i32 {
            return a + b;
        }

        fun do_nothing() -> void {
            return;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 16. return 文の型不一致テスト（戻り値型と異なる式を返す）
TEST(TypeCheckerTest, ReturnTypeMismatchError) {
    const char* source = R"(
        fun bad_calc() -> i32 {
            return 3.14;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Return type mismatch"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 17. return 文の空returnエラーテスト（非void関数で値を返さない）
TEST(TypeCheckerTest, ReturnEmptyInNonVoidError) {
    const char* source = R"(
        fun need_value() -> i32 {
            return;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Non-void function must return a value"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 18. return 文のvoid関数での値返却エラーテスト
TEST(TypeCheckerTest, ReturnValueInVoidError) {
    const char* source = R"(
        fun void_func() -> void {
            return 100;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);

    EXPECT_FALSE(checker.check_all());
    ASSERT_EQ(checker.get_errors().size(), 1);
    EXPECT_NE(checker.get_errors()[0].message.find("Cannot return a value from void function"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 同名の関数が2回宣言された場合にエラーになるかテスト
TEST(TypeCheckerTest, DuplicateFunctionDeclaration) {
    const char* source = R"(
        fun update() -> void {}
        fun update() -> void {}
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Duplicate function declaration") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 正常な関数呼び出しのテスト
TEST(TypeCheckerTest, CallExpressionValid) {
    const char* source = R"(
        fun add(a: i32, b: i32) -> i32 {
            return a + b;
        }
        fun main() -> void {
            val res: i32 = add(10, 20);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 関数呼び出し：引数の型不一致エラー
TEST(TypeCheckerTest, CallExpressionArgumentTypeMismatch) {
    const char* source = R"(
        fun add(a: i32, b: i32) -> i32 {
            return a + b;
        }
        fun main() -> void {
            val res = add(10, true);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Function argument type mismatch") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 関数呼び出し：引数の個数不一致エラー
TEST(TypeCheckerTest, CallExpressionArgumentCountMismatch) {
    const char* source = R"(
        fun add(a: i32, b: i32) -> i32 {
            return a + b;
        }
        fun main() -> void {
            val res = add(10);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Function argument count mismatch") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 関数呼び出し：未定義関数エラー
TEST(TypeCheckerTest, CallExpressionUndefinedFunction) {
    const char* source = R"(
        fun main() -> void {
            val res = unknown_func(10);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);
    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Undefined function") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列リテラル：正常系（要素型の一致と型推論）
TEST(TypeCheckerTest, ArrayLiteralValid) {
    const char* source = R"(
        fun main() -> void {
            val scores = [100, 200, 300];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列リテラル：空配列 []
TEST(TypeCheckerTest, ArrayLiteralEmpty) {
    const char* source = R"(
        fun main() -> void {
            val empty = [];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列リテラル：要素型不一致エラー
TEST(TypeCheckerTest, ArrayLiteralElementTypeMismatch) {
    const char* source = R"(
        fun main() -> void {
            val bad = [100, 2.5, 300];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Array element type mismatch") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列インデックスアクセス：正常系（配列から要素型を取得）
TEST(TypeCheckerTest, IndexAccessValid) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            val first: i32 = scores[0];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列インデックスアクセス：インデックスが非整数エラー
TEST(TypeCheckerTest, IndexAccessNonInteger) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            val first = scores[1.5];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Array index must be an integer") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列インデックスアクセス：配列以外へのインデックスエラー
TEST(TypeCheckerTest, IndexAccessNonArray) {
    const char* source = R"(
        fun main() -> void {
            val num: i32 = 100;
            val first = num[0];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Cannot index non-array type") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 配列インデックスアクセス：取得した要素の型不一致エラー
TEST(TypeCheckerTest, IndexAccessTypeMismatch) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            val first: f32 = scores[0];
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Variable type annotation does not match initial value type") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 代入文（L-Value）：配列要素への代入（正常系）
TEST(TypeCheckerTest, AssignmentIndexAccessValid) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            scores[0] = 999;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 代入文（L-Value）：配列要素への型不一致代入エラー
TEST(TypeCheckerTest, AssignmentIndexAccessTypeMismatch) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            scores[0] = 3.14;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Type mismatch in assignment") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 代入文（L-Value）：配列要素代入時のインデックス非整数エラー
TEST(TypeCheckerTest, AssignmentIndexAccessNonInteger) {
    const char* source = R"(
        fun main() -> void {
            val scores: [i32; 3] = [100, 200, 300];
            scores[1.5] = 999;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Array index must be an integer") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 括弧式：算術演算での優先順位制御
TEST(TypeCheckerTest, ParenthesizedExpressionArithmetic) {
    const char* source = R"(
        fun main() -> void {
            val a: i32 = 10;
            val b: i32 = 20;
            val c: i32 = (a + b) * 3;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 括弧式：論理式・否定演算での活用
TEST(TypeCheckerTest, ParenthesizedExpressionLogical) {
    const char* source = R"(
        fun main() -> void {
            val x: i32 = 5;
            val flag: bool = not (x > 0 && x < 10);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 括弧式：多重ネスト
TEST(TypeCheckerTest, ParenthesizedExpressionNested) {
    const char* source = R"(
        fun main() -> void {
            val res: i32 = ((1 + 2) * (3 + 4));
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 括弧式：型不一致エラーの検出
TEST(TypeCheckerTest, ParenthesizedExpressionTypeMismatch) {
    const char* source = R"(
        fun main() -> void {
            val res: i32 = (1.5 + 2.5);
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Variable type annotation does not match initial value type") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 複合代入演算子：正常系（変数、メンバアクセス、配列要素）
TEST(TypeCheckerTest, CompoundAssignmentValid) {
    const char* source = R"(
        fun main() -> void {
            var a: i32 = 10;
            a += 5;
            a -= 2;
            a *= 3;
            a /= 4;

            var f: f32 = 1.0;
            f += 2.0;
            f -= 0.5;
            f *= 2.0;
            f /= 1.5;

            val scores: [i32; 3] = [10, 20, 30];
            scores[0] += 5;
            scores[1] *= 2;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 複合代入演算子：非算術型への適用エラー（bool += bool）
TEST(TypeCheckerTest, CompoundAssignmentNonArithmeticError) {
    const char* source = R"(
        fun main() -> void {
            var flag: bool = true;
            flag += false;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Compound assignment operator requires arithmetic type") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 複合代入演算子：型不一致エラー（i32 += f32）
TEST(TypeCheckerTest, CompoundAssignmentTypeMismatchError) {
    const char* source = R"(
        fun main() -> void {
            var count: i32 = 10;
            count += 3.14;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Type mismatch in assignment") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 複合代入演算子：イミュータブル変数への代入エラー
TEST(TypeCheckerTest, CompoundAssignmentImmutableError) {
    const char* source = R"(
        fun main() -> void {
            val speed: i32 = 100;
            speed += 10;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Cannot assign to immutable variable") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// if-else 文：正常系（if ブロックと else ブロックの両方で代入）
TEST(TypeCheckerTest, IfElseValid) {
    const char* source = R"(
        fun main() -> void {
            var x: i32 = 0;
            val flag: bool = true;
            if flag {
                x = 10;
            } else {
                x = 20;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// if - else if - else 文：正常系（多段階条件分岐）
TEST(TypeCheckerTest, IfElseIfElseValid) {
    const char* source = R"(
        fun main() -> void {
            var res: i32 = 0;
            val c1: bool = true;
            val c2: bool = false;
            if c1 {
                res = 1;
            } else if c2 {
                res = 2;
            } else {
                res = 3;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// else if 節：条件式が bool 以外（i32）のエラー検出
TEST(TypeCheckerTest, IfElseIfConditionTypeError) {
    const char* source = R"(
        fun main() -> void {
            val count: i32 = 10;
            val flag: bool = true;
            if flag {
                var a: i32 = 1;
            } else if count {
                var b: i32 = 2;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("If condition must be bool") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// else ブロック内：代入の型不一致エラー検出
TEST(TypeCheckerTest, IfElseBlockAssignmentTypeError) {
    const char* source = R"(
        fun main() -> void {
            var x: i32 = 0;
            val flag: bool = true;
            if flag {
                x = 10;
            } else {
                x = 3.14;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("Type mismatch in assignment") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// ループ制御文：正常系（while ループ内での break と continue）
TEST(TypeCheckerTest, LoopControlValid) {
    const char* source = R"(
        fun main() -> void {
            var timer: i32 = 0;
            val running: bool = true;
            val flag: bool = true;
            while running {
                if flag {
                    break;
                }
                timer += 1;
                continue;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// ループ制御文：ループ外での break エラー検出
TEST(TypeCheckerTest, LoopControlBreakOutsideLoopError) {
    const char* source = R"(
        fun main() -> void {
            break;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("break statement outside of loop") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// ループ制御文：ループ外（if 文内）での continue エラー検出
TEST(TypeCheckerTest, LoopControlContinueOutsideLoopError) {
    const char* source = R"(
        fun main() -> void {
            val flag: bool = true;
            if flag {
                continue;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());
    EXPECT_TRUE(errors[0].message.find("continue statement outside of loop") != std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// ループ制御文：forEach ループ内での break エラー検出
TEST(TypeCheckerTest, LoopControlBreakInsideForEachError) {
    const char* source = R"(
        fun main() -> void {
            forEach Monster {
                break;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_FALSE(errors.empty());

    bool found_expected_error = false;
    for (const auto& err : errors) {
        if (err.message.find("break is not allowed inside forEach loop") != std::string::npos) {
            found_expected_error = true;
            break;
        }
    }
    EXPECT_TRUE(found_expected_error);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// if / while 文：比較式による条件判定の正常系（例: if n <= 1, while i < 10）
TEST(TypeCheckerTest, IfAndWhileBinaryConditionValid) {
    const char* source = R"(
        fun fact(n: i32) -> i32 {
            if n <= 1 {
                return 1;
            }
            var i: i32 = 1;
            var acc: i32 = 1;
            while i <= n {
                acc = acc * i;
                i += 1;
            }
            return acc;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// if / while 文：算術式（i32）を条件に指定した際の型エラー検出
TEST(TypeCheckerTest, IfAndWhileArithmeticConditionError) {
    const char* source = R"(
        fun main() -> i32 {
            var x: i32 = 5;
            if x + 1 {
                return 1;
            }
            while x - 1 {
                x -= 1;
            }
            return 0;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_EQ(errors.size(), 2u);
    EXPECT_NE(errors[0].message.find("If condition must be bool"), std::string::npos);
    EXPECT_NE(errors[1].message.find("While condition must be bool"), std::string::npos);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// 診断表示：指定行の文字列切り出し (get_source_line) の単体テスト
TEST(DiagnosticTest, GetSourceLine) {
    std::string_view source = "line 1\nline 2 with carriage return\r\nline 3";
    EXPECT_EQ(axiom::get_source_line(source, 1), "line 1");
    EXPECT_EQ(axiom::get_source_line(source, 2), "line 2 with carriage return");
    EXPECT_EQ(axiom::get_source_line(source, 3), "line 3");
    EXPECT_EQ(axiom::get_source_line(source, 0), "");
    EXPECT_EQ(axiom::get_source_line(source, 4), "");
}

// 診断表示：案 A（3行・ファイル:行:列・ガター・下線）レンダリングの単体テスト
TEST(DiagnosticTest, RenderDiagnosticWithLocation) {
    std::string_view source = "fun main() -> void {\n    if n + 1 {\n        return;\n    }\n}";
    axiom::Diagnostic diag{
        .function_name_id = 1,
        .message = "main: If condition must be bool",
        .location = axiom::SourceLocation{ .line = 2, .column = 8, .length = 5 },
    };

    std::ostringstream oss;
    axiom::render_diagnostic(oss, diag, source, "examples/fact.ax", false);

    std::string expected =
        "examples/fact.ax:2:8: error: main: If condition must be bool\n"
        "  2 |     if n + 1 {\n"
        "    |        ^^^^^\n";

    EXPECT_EQ(oss.str(), expected);
}

// 診断表示：位置情報がない場合の 1 行フォールバック単体テスト
TEST(DiagnosticTest, RenderDiagnosticFallbackWithoutLocation) {
    axiom::Diagnostic diag{
        .function_name_id = 1,
        .message = "main: Unknown error",
        .location = axiom::SourceLocation{},
    };

    std::ostringstream oss;
    axiom::render_diagnostic(oss, diag, "", "examples/fact.ax", false);

    std::string expected = "examples/fact.ax: error: main: Unknown error\n";
    EXPECT_EQ(oss.str(), expected);
}

// TypeChecker: エラー発生時に AST ノードから SourceLocation が正しく捕捉されるかの検証
TEST(TypeCheckerTest, SourceLocationCapturedInError) {
    const char* source = R"(
        fun main() -> void {
            if 10 + 20 {
                return;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(checker.check_all());

    const auto& errors = checker.get_errors();
    ASSERT_EQ(errors.size(), 1u);
    EXPECT_TRUE(errors[0].location.is_valid());
    // 3行目の "10 + 20" の位置（line = 3）
    EXPECT_EQ(errors[0].location.line, 3u);
    EXPECT_GT(errors[0].location.column, 1u);
    EXPECT_GT(errors[0].location.length, 0u);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// TypeChecker: entity 宣言されたターゲットに対する forEach はエラーにならない
TEST(TypeCheckerTest, ForEachDeclaredEntityValid) {
    const char* source = R"(
        entity Monster {
            hp: i32,
        }

        fun update() -> void {
            forEach Monster {
                return;
            }
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry registry(interner);

    TSParser* parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode root_node = ts_tree_root_node(tree);

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    axiom::ComponentRegistry_DOD comp_reg;
    axiom::TypeChecker checker(source, analyzer.get_functions(), registry, interner, comp_reg, analyzer.get_entities());
    EXPECT_TRUE(checker.check_all());
    EXPECT_TRUE(checker.get_errors().empty());

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

// TypeChecker: 組み込み出力関数 (print_i32, print_f32, print_bool) の型検査（正常系・異常系）
TEST(TypeCheckerTest, BuiltinPrintFunctionsValidAndTypeMismatch) {
    const char* valid_source = R"(
        fun main() -> i32 {
            print_i32(42);
            print_f32(2.5);
            print_bool(true);
            return 0;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        fun main() -> i32 {
            print_i32(2.5);
            return 0;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source, bad_analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(bad_checker.check_all());
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

// Analyzer: entity 定義の DOD 抽出（コンポーネント & 自前フィールド）と spawn 文の抽出
TEST(AnalyzerTest, ExtractEntityRegistryAndSpawn) {
    const char* source = R"(
        entity Monster {
            Position,
            Velocity,
            hp: i32,
            is_active: bool,
        }

        fun main() -> i32 {
            spawn Monster {
                Position.x = 10.0,
                Velocity.vx = 1.5,
                hp = 100,
                is_active = true,
            };
            return 0;
        }
    )";

    axiom::StringInterner interner;
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree      = ts_parser_parse_string(parser, nullptr, source, static_cast<uint32_t>(strlen(source)));
    TSNode  root_node = ts_tree_root_node(tree);
    EXPECT_FALSE(ts_node_has_error(root_node));

    axiom::Analyzer analyzer(source, interner);
    analyzer.analyze_root(root_node);

    const auto& entities = analyzer.get_entity_registry();
    ASSERT_EQ(entities.names.size(), 1U);
    EXPECT_EQ(interner.GetString(entities.names[0]), "Monster");

    ASSERT_EQ(entities.comp_counts[0], 2U);
    EXPECT_EQ(interner.GetString(entities.comp_ids[entities.comp_starts[0] + 0]), "Position");
    EXPECT_EQ(interner.GetString(entities.comp_ids[entities.comp_starts[0] + 1]), "Velocity");

    ASSERT_EQ(entities.field_counts[0], 2U);
    EXPECT_EQ(interner.GetString(entities.field_names[entities.field_starts[0] + 0]), "hp");
    EXPECT_EQ(interner.GetString(entities.field_types[entities.field_starts[0] + 0]), "i32");
    EXPECT_EQ(interner.GetString(entities.field_names[entities.field_starts[0] + 1]), "is_active");
    EXPECT_EQ(interner.GetString(entities.field_types[entities.field_starts[0] + 1]), "bool");

    ASSERT_EQ(analyzer.get_functions().size(), 1U);
    const auto& spawns = analyzer.get_functions()[0].spawn_statements;
    ASSERT_EQ(spawns.size(), 1U);
    EXPECT_EQ(interner.GetString(spawns[0].entity_id), "Monster");
    EXPECT_EQ(spawns[0].initializers.size(), 4U);

    ts_tree_delete(tree);
    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, ModuloInt32OnlyAndTypeMismatch) {
    const char* valid_source = R"(
        fun mod_test(a: i32, b: i32) -> i32 {
            val r: i32 = a % b;
            return r % 3;
        }
    )";

    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        fun main() -> i32 {
            val f: f32 = 10.0 % 3.0;
            val b: i32   = 10 % true;
            return 0;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source, bad_analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(bad_checker.check_all());
    EXPECT_EQ(bad_checker.get_errors().size(), 2U);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, ForLoopValidAndDiagnosticLocations) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        fun sum_loop() -> i32 {
            var acc: i32 = 0;
            for (var i: i32 = 0; i < 6; i += 1) {
                if i % 2 == 1 {
                    continue;
                }
                if i == 4 {
                    break;
                }
                acc += i;
            }
            return acc;
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        fun bad_for() -> void {
            for (var i: i32 = 0; i + 1; i += 1) {
            }
            continue;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source, bad_analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_EQ(bad_checker.get_errors().size(), 2U);
    EXPECT_NE(bad_checker.get_errors()[0].message.find("For condition must be bool"), std::string::npos);
    EXPECT_NE(bad_checker.get_errors()[1].message.find("continue statement outside of loop"), std::string::npos);
    EXPECT_TRUE(bad_checker.get_errors()[1].location.is_valid());
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, UnaryMinusAndExplicitCastTypeChecking) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        fun calc(x: i32, y: f32) -> i32 {
            val a: i32 = -x * 2;
            val b: f32 = -y + (a as f32);
            val c: i32 = -(b as i32);
            val d: i32 = c as i32;
            return d;
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        fun bad() -> i32 {
            val a = -true;
            val b: i32 = true as i32;
            return b;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source, bad_analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_EQ(bad_checker.get_errors().size(), 2U);
    EXPECT_NE(bad_checker.get_errors()[0].message.find("Operand of unary '-' must be i32 or f32"), std::string::npos);
    EXPECT_NE(bad_checker.get_errors()[1].message.find("Unsupported cast"), std::string::npos);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, MathBuiltinsTypeChecking) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        fun calc(x: i32, y: f32) -> f32 {
            val a: i32 = abs_i32(x) + min_i32(x, 10) + max_i32(x, -10) + clamp_i32(x, 0, 100);
            val b: f32 = abs_f32(y) + min_f32(y, 1.0) + max_f32(y, -1.0) + clamp_f32(y, 0.0, 1.0);
            return sqrt_f32(b) + (a as f32);
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source, analyzer.get_functions(), registry, interner);
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        fun bad() -> i32 {
            val a: i32 = abs_i32(1.5);
            val b: i32 = clamp_i32(1, 2);
            return a + b;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source, bad_analyzer.get_functions(), registry, interner);
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_EQ(bad_checker.get_errors().size(), 2U);
    EXPECT_NE(bad_checker.get_errors()[0].message.find("Function argument type mismatch"), std::string::npos);
    EXPECT_NE(bad_checker.get_errors()[1].message.find("Function argument count mismatch"), std::string::npos);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, StructDeclarationLiteralAndMemberAccess) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        struct Vec2 {
            x: f32,
            y: f32,
        }

        fun calc() -> f32 {
            val a: Vec2 = Vec2 { x: 1.5, y: 2.5 };
            var b = a;
            b.x += 3.0;
            return a.x + b.x + b.y;
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source,
                                     analyzer.get_functions(),
                                     registry,
                                     interner,
                                     axiom::ComponentRegistry_DOD{},
                                     analyzer.get_entities(),
                                     analyzer.get_entity_registry(),
                                     analyzer.get_structs());
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        struct Vec2 { x: f32, y: f32 }
        fun bad() -> f32 {
            val a = Vec2 { x: 1.0, y: 2.0 };
            a.x = 5.0;
            val b = Vec2 { x: 1.0 };
            return a.z;
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source,
                                   bad_analyzer.get_functions(),
                                   registry,
                                   interner,
                                   axiom::ComponentRegistry_DOD{},
                                   bad_analyzer.get_entities(),
                                   bad_analyzer.get_entity_registry(),
                                   bad_analyzer.get_structs());
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_GE(bad_checker.get_errors().size(), 3U);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, StructParameterAndReturnTypeChecking) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        struct Vec2 { x: f32, y: f32 }
        struct Hit { ok: bool, dist: i32 }

        fun add_vec(a: Vec2, b: Vec2) -> Vec2 {
            return Vec2 { x: a.x + b.x, y: a.y + b.y };
        }

        fun score(h: Hit) -> i32 {
            if h.ok {
                return h.dist;
            }
            return 0;
        }

        fun main() -> i32 {
            val a = Vec2 { x: 1.0, y: 2.0 };
            val b = Vec2 { x: 3.0, y: 4.0 };
            val c = add_vec(a, b);
            val h = Hit { ok: true, dist: (c.x + c.y) as i32 };
            return score(h);
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source,
                                     analyzer.get_functions(),
                                     registry,
                                     interner,
                                     axiom::ComponentRegistry_DOD{},
                                     analyzer.get_entities(),
                                     analyzer.get_entity_registry(),
                                     analyzer.get_structs());
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        struct Vec2 { x: f32, y: f32 }
        struct TooMany {
            f0: f32, f1: f32, f2: f32, f32_a: f32, f4: f32,
            f5: f32, f6: f32, f7: f32, f8: f32,
        }
        fun take_vec(v: Vec2) -> f32 { return v.x; }
        fun overflow_ret(x: TooMany) -> TooMany { return x; }
        fun bad() -> f32 { return take_vec(1.0); }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source,
                                   bad_analyzer.get_functions(),
                                   registry,
                                   interner,
                                   axiom::ComponentRegistry_DOD{},
                                   bad_analyzer.get_entities(),
                                   bad_analyzer.get_entity_registry(),
                                   bad_analyzer.get_structs());
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_GE(bad_checker.get_errors().size(), 3U);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, ExternFunctionDeclarationAndCalls) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        struct Vec2 { x: f32, y: f32 }

        extern fun host_scale(v: Vec2, s: f32) -> Vec2;
        extern fun host_log(code: i32) -> void;

        pub fun step(x: f32, y: f32) -> i32 {
            val v = Vec2 { x: x, y: y };
            val out = host_scale(v, 2.0);
            host_log(42);
            return (out.x + out.y) as i32;
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source,
                                     analyzer.get_functions(),
                                     registry,
                                     interner,
                                     axiom::ComponentRegistry_DOD{},
                                     analyzer.get_entities(),
                                     analyzer.get_entity_registry(),
                                     analyzer.get_structs());
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        extern fun host_log(code: i32) -> void;
        fun bad() -> void {
            host_log(true);
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source,
                                   bad_analyzer.get_functions(),
                                   registry,
                                   interner,
                                   axiom::ComponentRegistry_DOD{},
                                   bad_analyzer.get_entities(),
                                   bad_analyzer.get_entity_registry(),
                                   bad_analyzer.get_structs());
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_EQ(bad_checker.get_errors().size(), 1U);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}

TEST(TypeCheckerTest, ErrorDeclarationUnionAndTryPropagation) {
    axiom::StringInterner interner;
    axiom::TypeRegistry   registry(interner);
    TSParser*             parser = ts_parser_new();
    ts_parser_set_language(parser, tree_sitter_axiom());

    const char* valid_source = R"(
        error MathError { DivByZero, Negative }

        fun safe_div(a: i32, b: i32) -> i32 || MathError {
            if b == 0 {
                return MathError.DivByZero;
            }
            if a < 0 {
                return MathError.Negative;
            }
            return a / b;
        }

        fun compute(a: i32, b: i32) -> i32 || MathError {
            val q = try safe_div(a, b);
            return q + 10;
        }
    )";
    TSTree* tree = ts_parser_parse_string(parser, nullptr, valid_source, static_cast<uint32_t>(strlen(valid_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(tree)));
    axiom::Analyzer analyzer(valid_source, interner);
    analyzer.analyze_root(ts_tree_root_node(tree));
    axiom::TypeChecker valid_checker(valid_source,
                                     analyzer.get_functions(),
                                     registry,
                                     interner,
                                     axiom::ComponentRegistry_DOD{},
                                     analyzer.get_entities(),
                                     analyzer.get_entity_registry(),
                                     analyzer.get_structs(),
                                     analyzer.get_error_decls());
    EXPECT_TRUE(valid_checker.check_all());
    EXPECT_TRUE(valid_checker.get_errors().empty());
    ts_tree_delete(tree);

    const char* bad_source = R"(
        error MathError { DivByZero }
        error IoError { NotFound }

        fun safe_div(a: i32, b: i32) -> i32 || MathError {
            if b == 0 {
                return MathError.Unknown;
            }
            return a / b;
        }

        fun bad_no_try() -> i32 {
            return safe_div(10, 2);
        }

        fun bad_mismatch() -> i32 || IoError {
            return try safe_div(10, 2);
        }
    )";
    TSTree* bad_tree = ts_parser_parse_string(parser, nullptr, bad_source, static_cast<uint32_t>(strlen(bad_source)));
    EXPECT_FALSE(ts_node_has_error(ts_tree_root_node(bad_tree)));
    axiom::Analyzer bad_analyzer(bad_source, interner);
    bad_analyzer.analyze_root(ts_tree_root_node(bad_tree));
    axiom::TypeChecker bad_checker(bad_source,
                                   bad_analyzer.get_functions(),
                                   registry,
                                   interner,
                                   axiom::ComponentRegistry_DOD{},
                                   bad_analyzer.get_entities(),
                                   bad_analyzer.get_entity_registry(),
                                   bad_analyzer.get_structs(),
                                   bad_analyzer.get_error_decls());
    EXPECT_FALSE(bad_checker.check_all());
    ASSERT_GE(bad_checker.get_errors().size(), 3U);
    ts_tree_delete(bad_tree);

    ts_parser_delete(parser);
}


