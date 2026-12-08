/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

// core/include/axiom/type_checker.h
//
// 【役割】
//   Analyzer が抽出した FunctionInfo リストを走査し、
//   型の整合性を検証する TypeChecker クラスを定義するヘッダー。
//
// 【処理フロー】
//   1. check_all() を呼ぶ → 全関数をループ
//   2. check_function() → 戻り値型・引数・ブロック内の各要素を検査
//   3. check_variables() / check_for_each_loops() / check_if_statements() / check_while_loops()
//      がそれぞれ専門の検査を担当
//   4. エラーがあれば report_error() で errors_ に追記
//   5. check_all() が errors_.empty() を返す（エラーなし=true）
//
// 【依存関係】
//   TypeRegistry  : 「この StringID は組み込み型か？」の問い合わせ先
//   SymbolTable   : 変数の宣言・スコープ管理・ルックアップ
//   StringInterner: StringID → 文字列への逆変換（エラーメッセージ生成に使用）

#pragma once

#include <vector>
#include <string>
#include <string_view>
#include <optional>
#include "axiom/base/compiler.h"
#include "axiom/base/diagnostic.h"
#include "axiom/base/error_table.h"
#include "axiom/base/registry.h"
#include "axiom/sema/type_system.h"
#include "axiom/sema/symbol_table.h"

namespace axiom {

/// 意味解析フェーズの型検査クラス。
///
/// コンストラクタで Analyzer の結果（FunctionInfo のリスト）と
/// TypeRegistry・StringInterner を受け取り、check_all() で検査を実行する。
///
/// 【使い方】
///   TypeChecker checker(functions, type_registry, interner);
///   if (!checker.check_all()) {
///       for (const auto& err : checker.get_errors()) { ... }
///   }
class TypeChecker {
public:
    /// @param functions     Analyzer が抽出した関数情報リストへの const 参照
    /// @param type_registry 組み込み型の問い合わせ先
    /// @param interner      StringID → 文字列の変換に使う（エラーメッセージ用）
    /// @param comp_registry ECSのコンポーネントレジストリ参照
    TypeChecker(std::string_view                 source_code,
                const std::vector<FunctionInfo>& functions,
                TypeRegistry&                    type_registry,
                StringInterner&                  interner,
                const ComponentRegistry_DOD&     comp_registry   = kEmptyComponentRegistry,
                const std::vector<StringID>&     entity_names    = kEmptyEntities,
                const EntityRegistry_DOD&          entity_registry = kEmptyEntityRegistry,
                const std::vector<StructInfo>&     structs         = kEmptyStructs,
                const std::vector<ErrorDeclInfo>&  error_decls     = kEmptyErrorDecls
                );

    TypeChecker(const std::vector<FunctionInfo>& functions,
                TypeRegistry& type_registry,
                StringInterner& interner)
        : TypeChecker("", functions, type_registry, interner) {}

    /// 全関数の型検査を実行する。
    /// @return エラーが1つもなければ true、あれば false
    [[nodiscard]] bool check_all();

    /// 蓄積されたエラーの一覧を取得する（check_all() 後に呼ぶ）。
    [[nodiscard]] const std::vector<TypeError>& get_errors() const noexcept { return errors_; }

private:

    // TODO テスト用の空のレジストリ
    inline static const ComponentRegistry_DOD kEmptyComponentRegistry{};
    inline static const std::vector<StringID> kEmptyEntities{};
    inline static const EntityRegistry_DOD      kEmptyEntityRegistry{};
    inline static const std::vector<StructInfo>    kEmptyStructs{};
    inline static const std::vector<ErrorDeclInfo> kEmptyErrorDecls{};

    // --- 外部から受け取るデータ（参照のみ、所有権はなし）---
    std::string_view source_;
    const std::vector<FunctionInfo>& functions_;
    TypeRegistry&   type_registry_;
    StringInterner& interner_;
    const ComponentRegistry_DOD& comp_registry_;
    const std::vector<StringID>& entity_names_;
    const EntityRegistry_DOD&    entity_registry_;
    const std::vector<StructInfo>& structs_;
    const std::vector<ErrorDeclInfo>& error_decls_;

    // --- 検査中に状態が変化するデータ ---
    SymbolTable            symbol_table_;  // スコープ管理付きの変数テーブル
    ErrorTable             error_table_;
    std::vector<TypeError> errors_;        // 検出したエラーの蓄積先
    std::optional<uint32_t> active_entity_idx_; // forEach 検査中の対象 entity インデックス
    StringID               active_func_error_type_id_ { kInvalidStringID };
    bool                   in_try_expr_ { false };

    // --- 内部の検証ロジック ---

    /// 1つの関数全体を検査する。enter_scope/exit_scope でスコープを管理する。
    void check_function(const FunctionInfo& func);

    /// TypeError を生成して errors_ に追加するユーティリティ。
    /// メッセージには関数名を自動的にプレフィックスとして付ける。
    void report_error(StringID func_id, std::string_view message, SourceLocation location = {});
    void report_error(StringID func_id, std::string_view message, TSNode node);

    /// ブロック（文の集まり）を処理する。
    /// 現在は ParameterInfo のベクタを受け取るが、将来的に StatementInfo 等に変わる可能性がある。
    void check_block(const std::vector<ParameterInfo>& statements);

    /// 変数宣言の配列を一括チェックし、シンボルテーブルにも登録する。
    void check_variables(StringID func_name, const std::vector<VariableInfo>& variables);

    /// forEach ループの配列を一括チェック（エンティティ型・条件式の型を確認）。
    [[nodiscard]] bool                    is_declared_entity(StringID entity_id) const;
    [[nodiscard]] std::optional<uint32_t> find_entity(StringID entity_id) const;
    [[nodiscard]] bool                    entity_has_component(uint32_t entity_idx, StringID comp_id) const;
    [[nodiscard]] StringID                find_entity_own_field(uint32_t entity_idx, StringID field_id) const;
    void check_for_each_loops(StringID func_name, const std::vector<ForEachInfo>& loops);
    void check_spawns(StringID func_name, const std::vector<SpawnInfo>& spawns);

    /// if 文の配列を一括チェック（条件式が bool 型かを確認）。
    void check_if_statements(StringID func_name, const std::vector<IfInfo>& if_stmts);

    /// while ループの配列を一括チェック（条件式が bool 型かを確認）。
    void check_while_loops(StringID func_name, const std::vector<WhileInfo>& while_loops);

    /// for ループの配列を一括チェック
    void check_for_loops(StringID func_name, const std::vector<ForInfo>& for_loops);

    StringID evaluate_number(TSNode node);

    StringID evaluate_identifier(TSNode node, StringID func_name);

    StringID evaluate_binary(TSNode node, StringID func_name);

    std::string_view get_node_text(TSNode node) const;

    [[nodiscard]] StringID get_node_string_id(TSNode node);

    StringID evaluate_unary(TSNode node, StringID func_name);

    StringID evaluate_cast(TSNode node, StringID func_name);

    /// 式の型評価
    StringID evaluate_expression(TSNode expr_node, StringID func_name);

    void check_assignments(StringID func_name, const std::vector<AssignmentInfo>& assignments);

    void check_return_statements(StringID func_name, StringID expected_return_type, StringID expected_error_type, const std::vector<ReturnInfo>& return_stmts);

    std::unordered_map<StringID, TypeRegistry::FunctionSignature> function_signatures_;

    void register_builtin_functions();
    void register_structs();
    void register_errors();
    void register_function_signature(const FunctionInfo& func);

    StringID evaluate_call(TSNode node, StringID func_name);
    StringID evaluate_try(TSNode node, StringID func_name);

    [[nodiscard]] const StructInfo*       find_struct(StringID name_id) const;
    [[nodiscard]] std::optional<uint32_t> find_component(StringID name_id) const;
    [[nodiscard]] bool                    is_array_type(StringID type_id) const;

    StringID evaluate_struct_literal(TSNode node, StringID func_name);
    StringID evaluate_member(TSNode node, StringID func_name);

    StringID evaluate_array_literal(TSNode literal_node, StringID func_name);

    StringID evaluate_index(TSNode node, StringID func_name);
    
    StringID extract_element_type(StringID array_type_id) const;
    [[nodiscard]] bool     is_arithmetic_type(StringID type_id) const;

    void check_loop_controls(StringID func_name, const std::vector<LoopControlInfo>& loop_controls);
};


} // namespace axiom