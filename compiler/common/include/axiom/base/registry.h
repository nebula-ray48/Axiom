/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

// core/include/axiom/registry.h
//
// 【役割】
//   Analyzer が Tree-sitter の AST から抽出した構文情報を保持する
//   「中間データ構造」を定義するヘッダー。
//
//   AST ノードを直接持ち回すのではなく、必要な情報だけを
//   StringID（整数）として抽出することで、後段の TypeChecker などが
//   Tree-sitter API に依存せず処理できるようになる。
//
// 【データフローでの位置付け】
//   Axiom ソース
//     → Tree-sitter パース
//     → Analyzer (analyzer.cpp)       ← ASTを走査してここで定義した構造体に変換
//     → TypeChecker (type_checker.cpp) ← FunctionInfo を使って型検査
//     → (将来) コード生成

#pragma once

#include <cstdint>
#include <vector>
#include <string_view>
#include <tree_sitter/api.h>

#include "axiom/base/compiler.h"

namespace axiom {

/// 関数の仮引数1つ分の情報。
/// 例: `(hp: int32)` → name_id="hp", type_id="int32"
struct ParameterInfo {
    StringID name_id;  // 引数名のStringID
    StringID type_id;  // 型名のStringID
};

/// 変数宣言1つ分の情報。
///
/// 例:
///   `val speed: float32 = 1.5` → name_id="speed", type_id="float32", is_mutable=false
///   `var count = 0`            → name_id="count",  type_id=kInvalidStringID, is_mutable=true
///
/// type_id が kInvalidStringID の場合は型が省略されており、型推論が必要。
/// has_explicit_type() でその確認ができる。
///
/// value_node は右辺の AST ノード。型推論（TODO）で使う予定。
struct VariableInfo {
    StringID name_id;   // 変数名
    StringID type_id;   // 型名（省略可能。省略時は kInvalidStringID）
    bool is_mutable;    // var なら true, val なら false
    TSNode value_node {};  // 右辺の AST ノード（型推論のために保持）
    StringID entity_id { kInvalidStringID }; // forEach 内の場合に有効な対象エンティティ

    /// 型が明示されているか？ kInvalidStringID でなければ true。
    [[nodiscard]] bool has_explicit_type() const noexcept { return is_valid(type_id); }
};

/// if 文1つ分の情報。
struct IfInfo {
    StringID condition_id { kInvalidStringID };  // 条件式に使われている変数名のID（後方互換用）
    TSNode condition_node {};                    // 条件式の AST ノード（式評価用）
    StringID entity_id { kInvalidStringID };     // forEach 内の場合に有効な対象エンティティ
};

/// forEach ループ1つ分の情報。
///
/// 例: `forEach Monster where is_active { ... }`
///   target_entity_id = "Monster"のID
///   condition_id     = "is_active"のID（省略時は kInvalidStringID）
///
/// has_condition() で条件式があるかを確認できる。
struct ForEachInfo {
    StringID target_entity_id { kInvalidStringID }; // 対象エンティティ（例: "Monster" のID）
    StringID condition_id { kInvalidStringID };     // 条件式フラグ（例: "is_active" のID、無ければ kInvalidStringID）
    TSNode   condition_node {};                    // 条件式の AST ノード（詳細解析用。将来の型推論に使う）

    /// 条件式が指定されているかどうかを判定する。
    [[nodiscard]] bool has_condition() const noexcept {
        return is_valid(condition_id);
    }
};

/// while ループ1つ分の情報。
struct WhileInfo {
    StringID condition_id { kInvalidStringID };  // 条件式に使われている変数名のID（後方互換用）
    TSNode condition_node {};                    // 条件式の AST ノード（式評価用）
};

/// for ループ1つ分の情報。
struct ForInfo {
    TSNode   init_node {};       // 初期化（例: var i = 0; / i = 0; / null可）
    TSNode   condition_node {};  // 条件式（例: i < 4 / null可 → bool 検査）
    TSNode   update_node {};     // 更新式（例: i += 1 / null可 → 代入・式検査）
    StringID entity_id { kInvalidStringID }; // forEach 内の場合のみ有効（任意）
};

/// break / continue 文 1つ分の情報
struct LoopControlInfo {
    TSNode node {};           // ASTノード（エラー報告の位置用）
    bool is_break { true };   // true: break, false: continue
    bool in_while_loop { false };   // while ループ内に存在するか
    bool in_foreach_loop { false }; // forEach ループ内に存在するか
};

/// 代入文 1つ分の情報
struct AssignmentInfo {
    TSNode left_node;   // 左辺のノード（"hp" などの変数名）
    TSNode right_node;  // 右辺のノード（"100" や "a + b" などの式）
    TSNode op_node {};
    StringID entity_id { kInvalidStringID }; // forEach 内の場合に有効な対象エンティティ
};

/// DOD (SoA) 形式で entity 定義を保持するレジストリ。
///
/// 例: `entity Monster { Position, Velocity, hp: int32, is_active: bool }`
///   names[0]        = "Monster"
///   comp_starts[0]  = 0, comp_counts[0]  = 2 -> comp_ids    = ["Position", "Velocity"]
///   field_starts[0] = 0, field_counts[0] = 2 -> field_names = ["hp", "is_active"]
///                                               field_types = ["int32", "bool"]
struct EntityRegistry_DOD {
    std::vector<StringID> names;
    std::vector<uint32_t> comp_starts;
    std::vector<uint32_t> comp_counts;
    std::vector<StringID> comp_ids;
    std::vector<uint32_t> field_starts;
    std::vector<uint32_t> field_counts;
    std::vector<StringID> field_names;
    std::vector<StringID> field_types;
};

/// spawn 文内のフィールド初期化 1つ分（例: `Position.x = 10.0` または `hp = 100`）
struct SpawnFieldInit {
    TSNode target_node {}; // member_expression または identifier
    TSNode value_node  {}; // 初期値式の AST ノード
};

/// spawn 文 1つ分の情報（例: `spawn Monster { Position.x = 10.0, hp = 100 };`）
struct SpawnInfo {
    StringID                    entity_id { kInvalidStringID }; // 生成対象エンティティ名
    TSNode                      node {};                        // エラー位置報告用
    std::vector<SpawnFieldInit> initializers;                   // 初期化フィールド一覧
};

/// return分 型検証
struct ReturnInfo {
    TSNode value_node{};

    [[nodiscard]] bool has_value() const noexcept {
        return value_node.id != nullptr && !ts_node_is_null(value_node);
    }
};

/// 関数宣言1つ分の情報。Analyzer が抽出し TypeChecker に渡す主要な中間データ。
///
/// 例:
///   fn update(dt: float32) -> void {
///       val speed: float32 = 1.0
///       forEach Monster where is_active { ... }
///   }
///
/// 各フィールドは Analyzer::analyze_function() / analyze_block() で収集される。
struct FunctionInfo {
    StringID name_id;         // 関数名のID（例: "update"）
    StringID return_type_id;  // 戻り値型のID（例: "void"）
    StringID error_type_id { kInvalidStringID }; // エラー共用型のエラー型ID（-> T || E の E）
    bool     is_extern { false };

    std::vector<ParameterInfo> parameters;      // 仮引数リスト
    std::vector<ForEachInfo>   for_each_loops;  // 関数内の forEach 一覧
    std::vector<IfInfo>        if_statements;   // 関数内の if 文一覧
    std::vector<WhileInfo>     while_loops;     // 関数内の while 一覧
    std::vector<ForInfo>       for_loops;
    std::vector<VariableInfo>  variables;       // 関数内の変数宣言一覧
    std::vector<AssignmentInfo> assignments;    // 変数の代入チェック
    std::vector<TSNode> expression_statements;   // 代入以外の単独式文（print_* 等の void 関数呼び出し）
    std::vector<StringID> expression_stmt_entities; // expression_statements と並列に保持する forEach 対象エンティティID
    std::vector<SpawnInfo> spawn_statements;     // 関数内の spawn 文一覧
    std::vector<ReturnInfo> return_statements;
    std::vector<LoopControlInfo> loop_controls;  // 関数内の break / continue 一覧
};

/// struct のフィールド 1 つ分の情報
struct StructFieldInfo {
    StringID name_id { kInvalidStringID };
    StringID type_id { kInvalidStringID };
};

/// 値型 struct 宣言 1 つ分の情報
struct StructInfo {
    StringID                     name_id { kInvalidStringID };
    std::vector<StructFieldInfo> fields;
    TSNode                       node {};
};

/// error 宣言 1 つ分の情報
struct ErrorDeclInfo {
    StringID              name_id { kInvalidStringID };
    std::vector<StringID> variants;
    TSNode                node {};
};

} // namespace axiom