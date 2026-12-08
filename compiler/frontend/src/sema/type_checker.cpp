/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

// core/src/type_checker.cpp
//
// 【役割】
//   TypeChecker クラスの実装。
//   Analyzer が抽出した FunctionInfo リストを走査し、
//   型の整合性を検証する（型検査フェーズ）。
//
// 【全体フロー】
//   check_all()
//     └─ check_function(func)          ← 関数ごとに呼ばれる
//           ├─ 戻り値型が組み込み型か確認
//           ├─ enter_scope()           ← 関数スコープ開始
//           ├─ 引数型をチェック → SymbolTable に登録
//           ├─ check_variables()       ← 変数宣言をチェック
//           ├─ check_for_each_loops()  ← forEach をチェック
//           ├─ check_if_statements()   ← if をチェック
//           ├─ check_while_loops()     ← while をチェック
//           └─ exit_scope()            ← 関数スコープ終了
//
// 【エラー報告の方針】
//   エラーが出ても即中断せず、全関数を最後まで検査する。
//   errors_ にすべてのエラーを蓄積し、check_all() の戻り値で成否を伝える。

#include "axiom/sema/type_checker.h"
#include "axiom/base/abi_layout.h"

namespace axiom {

TypeChecker::TypeChecker(std::string_view source_code,
                         const std::vector<FunctionInfo>& functions,
                         TypeRegistry& type_registry,
                         StringInterner& interner,
                         const ComponentRegistry_DOD& comp_registry,
                         const std::vector<StringID>& entity_names,
                         const EntityRegistry_DOD& entity_registry,
                         const std::vector<StructInfo>& structs,
                         const std::vector<ErrorDeclInfo>& error_decls)
    : source_(source_code),
      functions_(functions),
      type_registry_(type_registry),
      interner_(interner),
      comp_registry_(comp_registry),
      entity_names_(entity_names),
      entity_registry_(entity_registry),
      structs_(structs),
      error_decls_(error_decls) {}


/// エラーを errors_ に追記する内部ユーティリティ。
/// func_id から関数名を逆引きしてメッセージのプレフィックスにする。
/// 例: func_id="update", message="Unknown return type"
///     → "update: Unknown return type" として格納される
void TypeChecker::report_error(StringID func_id, std::string_view message, SourceLocation location) {
    axiom::report_error(errors_, func_id, message, &interner_, location);
}

void TypeChecker::report_error(StringID func_id, std::string_view message, TSNode node) {
    axiom::report_error(errors_, func_id, message, &interner_, node);
}

void TypeChecker::register_builtin_functions() {
    const StringID void_id = type_registry_.get_void();
    const StringID i32_id  = type_registry_.get_int32();
    const StringID f32_id  = type_registry_.get_float32();
    const StringID bool_id = type_registry_.get_bool();

    auto register_fn = [&](std::string_view name, StringID ret, std::initializer_list<StringID> params) {
        function_signatures_[interner_.Intern(name)] = TypeRegistry::FunctionSignature{
            .return_type_id  = ret,
            .parameter_types = std::vector<StringID>(params),
        };
    };

    register_fn("print_i32",  void_id, { i32_id });
    register_fn("print_f32",  void_id, { f32_id });
    register_fn("print_bool", void_id, { bool_id });

    register_fn("abs_i32",   i32_id, { i32_id });
    register_fn("abs_f32",   f32_id, { f32_id });
    register_fn("min_i32",   i32_id, { i32_id, i32_id });
    register_fn("min_f32",   f32_id, { f32_id, f32_id });
    register_fn("max_i32",   i32_id, { i32_id, i32_id });
    register_fn("max_f32",   f32_id, { f32_id, f32_id });
    register_fn("clamp_i32", i32_id, { i32_id, i32_id, i32_id });
    register_fn("clamp_f32", f32_id, { f32_id, f32_id, f32_id });
    register_fn("sqrt_f32",  f32_id, { f32_id });
}

void TypeChecker::register_function_signature(const FunctionInfo& func) {

    if (function_signatures_.contains(func.name_id)) {
        report_error(func.name_id, "Duplicate function declaration");
        return;
    }

    std::vector<StringID> param_types;
    param_types.reserve(func.parameters.size());
    for (const auto& param : func.parameters) {
        param_types.push_back(param.type_id);
    }
    // 3. マップに保存する
    function_signatures_[func.name_id] = TypeRegistry::FunctionSignature{
        .return_type_id  = func.return_type_id,
        .parameter_types = std::move(param_types),
        .error_type_id   = func.error_type_id,
    };

}

void TypeChecker::register_errors() {
    error_table_ = ErrorTable{};
    for (const auto& e : error_decls_) {
        std::string_view              err_name = interner_.GetString(e.name_id);
        std::vector<std::string_view> variant_views;
        variant_views.reserve(e.variants.size());
        for (StringID vid : e.variants) {
            variant_views.push_back(interner_.GetString(vid));
        }
        if (type_registry_.is_known_type(e.name_id) || !register_error(error_table_, err_name, variant_views)) {
            report_error(e.name_id, "Duplicate or invalid error declaration", e.node);
        }
    }
}

void TypeChecker::register_structs() {
    for (size_t i = 0; i < structs_.size(); ++i) {
        const StructInfo& s = structs_[i];
        if (type_registry_.is_known_type(s.name_id)) {
            report_error(s.name_id, "Duplicate struct or type declaration", s.node);
            continue;
        }
        for (size_t j = 0; j < s.fields.size(); ++j) {
            const StructFieldInfo& f = s.fields[j];
            if (!type_registry_.is_builtin(f.type_id) || f.type_id == type_registry_.get_void()) {
                report_error(s.name_id,
                             "Unknown or unsupported struct field type: " + std::string(interner_.GetString(f.type_id)),
                             s.node);
            }
            for (size_t k = 0; k < j; ++k) {
                if (s.fields[k].name_id == f.name_id) {
                    report_error(s.name_id,
                                 "Duplicate struct field name: " + std::string(interner_.GetString(f.name_id)),
                                 s.node);
                    break;
                }
            }
        }
        type_registry_.register_user_type(s.name_id);
    }
}

/// 全関数を型検査する。エラーが1つもなければ true を返す。
bool TypeChecker::check_all() {
    register_builtin_functions();
    register_structs();
    register_errors();

    for (const auto& func : functions_) {
        register_function_signature(func);
    }

    for (const auto& func : functions_) {
        check_function(func);
    }

    return errors_.empty();
}

StringID TypeChecker::get_node_string_id(TSNode node) {
    if (ts_node_is_null(node)) return kInvalidStringID;
    return interner_.Intern(get_node_text(node));
}

/// 1つの関数を型検査する。
///
/// 手順:
///   1. 戻り値型が組み込み型として認識できるか確認
///   2. enter_scope() で関数スコープを開始
///   3. 引数の型を確認し、SymbolTable に登録（重複引数名もここで検出）
///   4. 変数・ループ・条件分岐を各サブ関数でチェック
///   5. exit_scope() でスコープを閉じる（関数内の変数をすべて消去）
void TypeChecker::check_function(const FunctionInfo& func) {
    auto append_type_lanes = [&](StringID type_id, std::vector<Lane>& lanes) {
        if (const StructInfo* s = find_struct(type_id)) {
            for (const auto& f : s->fields) {
                lanes.push_back((f.type_id == type_registry_.get_float32()) ? Lane::Float : Lane::Int);
            }
        } else if (type_id != type_registry_.get_void()) {
            lanes.push_back((type_id == type_registry_.get_float32()) ? Lane::Float : Lane::Int);
        }
    };

    // 戻り値型が未知の型ではないかチェック
    if (!type_registry_.is_known_type(func.return_type_id)) {
        report_error(func.name_id, "Unknown return type");
    } else if (find_struct(func.return_type_id) != nullptr) {
        std::vector<Lane> ret_lanes;
        append_type_lanes(func.return_type_id, ret_lanes);
        const std::vector<RegAssignment> ret_abi = assign_abi_registers(ret_lanes);
        for (const auto& r : ret_abi) {
            if (!r.ok) {
                report_error(func.name_id, "Struct return type exceeds ABI register limit (max 8 int / 8 float fields)");
                break;
            }
        }
    }

    if (is_valid(func.error_type_id) && !has_error_type(error_table_, interner_.GetString(func.error_type_id))) {
        report_error(func.name_id, "Unknown error type in return signature");
    }

    const StringID prev_error_type_id = active_func_error_type_id_;
    active_func_error_type_id_        = func.error_type_id;

    symbol_table_.enter_scope(); // 関数のスコープに入る

    // 1. 引数の登録
    std::vector<Lane> param_lanes;
    for (const auto& param : func.parameters) {
        if (!type_registry_.is_known_type(param.type_id)) {
            report_error(func.name_id, "Unknown parameter type");
        } else {
            append_type_lanes(param.type_id, param_lanes);
        }
        // SymbolTable に登録。引数は val 扱い（is_mutable=false）
        bool success = symbol_table_.declare(param.name_id, param.type_id, false);
        if (!success) {
            report_error(func.name_id, "Duplicate parameter name");
        }
    }
    if (!param_lanes.empty()) {
        const std::vector<RegAssignment> param_abi = assign_abi_registers(param_lanes);
        for (const auto& p : param_abi) {
            if (!p.ok) {
                report_error(func.name_id, "Function parameters exceed ABI register limit (max 8 int / 8 float values)");
                break;
            }
        }
    }

    if (func.is_extern) {
        active_func_error_type_id_ = prev_error_type_id;
        symbol_table_.exit_scope();
        return;
    }

    // 2. 変数宣言の一括検査
    check_variables(func.name_id, func.variables);

    // 3. ループや条件分岐の一括検査（今回は空の枠組みだけ作ります）
    check_for_each_loops(func.name_id, func.for_each_loops);
    check_spawns(func.name_id, func.spawn_statements);
    check_if_statements(func.name_id, func.if_statements);
    check_while_loops(func.name_id, func.while_loops);
    check_for_loops(func.name_id, func.for_loops);
    check_loop_controls(func.name_id, func.loop_controls);
    check_assignments(func.name_id, func.assignments);
    for (size_t i = 0; i < func.expression_statements.size(); ++i) {
        const auto prev_entity = active_entity_idx_;
        if (i < func.expression_stmt_entities.size() && is_valid(func.expression_stmt_entities[i])) {
            active_entity_idx_ = find_entity(func.expression_stmt_entities[i]);
        }
        (void)evaluate_expression(func.expression_statements[i], func.name_id);
        active_entity_idx_ = prev_entity;
    }
    check_return_statements(func.name_id, func.return_type_id, func.error_type_id, func.return_statements);

    active_func_error_type_id_ = prev_error_type_id;
    symbol_table_.exit_scope(); // 関数のスコープから出る
}

/// 変数宣言リストを型検査し、SymbolTable に登録する。
///
/// 各変数について:
///   - 型が明示されている場合: TypeRegistry で既知の型かチェック
///   - 型が省略されている場合: 型推論が必要（現在は TODO）
///   - SymbolTable に declare して、同スコープ内の重複名もチェック
void TypeChecker::check_variables(StringID func_name, const std::vector<VariableInfo>& variables) {
    for (const auto& var : variables) {
        StringID expr_type = kInvalidStringID;

        // 右辺ノードが存在する場合のみ式を評価
        if (var.value_node.id != nullptr && !ts_node_is_null(var.value_node)) {
            const auto prev_entity = active_entity_idx_;
            if (is_valid(var.entity_id)) {
                active_entity_idx_ = find_entity(var.entity_id);
            }
            expr_type = evaluate_expression(var.value_node, func_name);
            active_entity_idx_ = prev_entity;
        }

        StringID final_type = var.type_id;

        if (var.has_explicit_type()) {
            // 組み込み型、struct型、配列型であれば有効な型とする
            bool is_valid_type = type_registry_.is_known_type(var.type_id) || is_array_type(var.type_id);
            if (!is_valid_type) {
                report_error(func_name, "Unknown variable type");
            } else if (is_valid(expr_type)) {
                // 右辺が空配列 [] の場合は、配列型への初期化として一致とみなす
                bool is_empty_array_init = (expr_type == interner_.Intern("[]") && is_array_type(var.type_id));
                if (var.type_id != expr_type && !is_empty_array_init) {
                    report_error(func_name,
                                 "Variable type annotation does not match initial value type (expected " +
                                     std::string(interner_.GetString(var.type_id)) + ", got " +
                                     std::string(interner_.GetString(expr_type)) + ")",
                                 var.value_node);
                }
            }
        }  else {
            // 型省略時は右辺から推論
            final_type = expr_type;
        }

        bool success = symbol_table_.declare(var.name_id, final_type, var.is_mutable);
        if (!success) {
            report_error(func_name, "Duplicate variable name");
        }
    }
}

bool TypeChecker::is_declared_entity(StringID entity_id) const {
    for (size_t i = 0; i < entity_names_.size(); ++i) {
        if (entity_names_[i] == entity_id) {
            return true;
        }
    }
    return false;
}

std::optional<uint32_t> TypeChecker::find_entity(StringID entity_id) const {
    for (uint32_t i = 0; i < entity_registry_.names.size(); ++i) {
        if (entity_registry_.names[i] == entity_id) {
            return i;
        }
    }
    return std::nullopt;
}

bool TypeChecker::entity_has_component(uint32_t entity_idx, StringID comp_id) const {
    uint32_t start = entity_registry_.comp_starts[entity_idx];
    uint32_t count = entity_registry_.comp_counts[entity_idx];
    for (uint32_t i = start; i < start + count; ++i) {
        if (entity_registry_.comp_ids[i] == comp_id) {
            return true;
        }
    }
    return false;
}

StringID TypeChecker::find_entity_own_field(uint32_t entity_idx, StringID field_id) const {
    uint32_t start = entity_registry_.field_starts[entity_idx];
    uint32_t count = entity_registry_.field_counts[entity_idx];
    for (uint32_t i = start; i < start + count; ++i) {
        if (entity_registry_.field_names[i] == field_id) {
            return entity_registry_.field_types[i];
        }
    }
    return kInvalidStringID;
}

void TypeChecker::check_spawns(StringID func_name, const std::vector<SpawnInfo>& spawns) {
    for (const auto& spawn : spawns) {
        auto entity_idx = find_entity(spawn.entity_id);
        if (!entity_idx) {
            report_error(func_name, "Unknown entity in spawn", spawn.node);
            continue;
        }

        for (const auto& init : spawn.initializers) {
            std::string_view target_kind = ts_node_type(init.target_node);
            StringID target_type = kInvalidStringID;

            if (target_kind == "member_expression") {
                TSNode obj_node = ts_node_child_by_field_name(init.target_node, "object", 6);
                StringID comp_id  = get_node_string_id(obj_node);
                if (!entity_has_component(*entity_idx, comp_id)) {
                    report_error(func_name, "Component does not belong to entity in spawn", spawn.node);
                }

                target_type = evaluate_member(init.target_node, func_name);
            } else {
                StringID field_id = get_node_string_id(init.target_node);
                target_type = find_entity_own_field(*entity_idx, field_id);

                if (!is_valid(target_type)) {
                    report_error(func_name, "Unknown field in spawn", spawn.node);
                }
            }

            StringID value_type = evaluate_expression(init.value_node, func_name);
            if (is_valid(target_type) && is_valid(value_type) && target_type != value_type) {
                report_error(func_name, "Type mismatch in spawn initializer", spawn.node);
            }
        }
    }
}

/// forEach ループリストを型検査する。
///
/// チェック内容:
///   1. target_entity_id（例: "Monster"）が TypeRegistry に存在するか
///      （現在は組み込み型のみ対応。将来はユーザー定義エンティティ型も対応予定）
///   2. 条件式が指定されている場合、その変数が SymbolTable に存在し bool 型かを確認
void TypeChecker::check_for_each_loops(StringID func_name, const std::vector<ForEachInfo>& loops) {
    for (const auto& loop : loops) {

        // 対象のエンティティ型が組み込み型または宣言済み entity に存在するかチェック
        if (!type_registry_.is_builtin(loop.target_entity_id) && !is_declared_entity(loop.target_entity_id) && !find_entity(loop.target_entity_id)) {
            report_error(func_name, "Unknown target entity in forEach");
        }

        // 条件フラグが指定されている場合のみチェック（has_condition() で has_condition = id != kInvalidStringID）
        if (loop.has_condition()) {
            if (loop.condition_node.id != nullptr && !ts_node_is_null(loop.condition_node)) {
                active_entity_idx_ = find_entity(loop.target_entity_id);
                StringID cond_type = evaluate_expression(loop.condition_node, func_name);
                active_entity_idx_ = std::nullopt;
                if (is_valid(cond_type) && cond_type != type_registry_.get_bool()) {
                    report_error(func_name, "forEach condition must be bool");
                }
            } else if (loop.has_condition()) {
                StringID cond_type = symbol_table_.lookup(loop.condition_id);

                if (cond_type == kInvalidStringID) {
                    // 条件式の変数がスコープ内に見つからない
                    report_error(func_name, "Undefined variable in forEach condition");
                } else if (cond_type != type_registry_.get_bool()) {
                    // 変数は存在するが bool 型ではない
                    report_error(func_name, "forEach condition must be bool");
                }
            }
        }
    }
}

/// if 文リストを型検査する。
///
/// チェック内容:
///   - 条件式として使われている変数が SymbolTable に存在するか
///   - その変数が bool 型かどうか
void TypeChecker::check_if_statements(StringID func_name, const std::vector<IfInfo>& if_stmts) {
    for (const auto& stmt : if_stmts) {
        if (stmt.condition_node.id != nullptr && !ts_node_is_null(stmt.condition_node)) {
            const auto prev_entity = active_entity_idx_;
            if (is_valid(stmt.entity_id)) {
                active_entity_idx_ = find_entity(stmt.entity_id);
            }
            StringID type_id = evaluate_expression(stmt.condition_node, func_name);
            active_entity_idx_ = prev_entity;
            if (is_valid(type_id) && type_id != type_registry_.get_bool()) {
                report_error(func_name, "If condition must be bool", stmt.condition_node);
            }
        } else if (is_valid(stmt.condition_id)) {
            StringID type_id = symbol_table_.lookup(stmt.condition_id);

            if (type_id == kInvalidStringID) {
                report_error(func_name, "Undefined variable in if condition");
            } else if (type_id != type_registry_.get_bool()) {
                report_error(func_name, "If condition must be bool");
            }
        }
    }
}

/// while ループリストを型検査する。
///
/// チェック内容は check_if_statements() と同様:
///   - 条件式として使われている変数が SymbolTable に存在するか
///   - その変数が bool 型かどうか
void TypeChecker::check_while_loops(StringID func_name, const std::vector<WhileInfo>& while_loops) {
    for (const auto& loop : while_loops) {
        if (loop.condition_node.id != nullptr && !ts_node_is_null(loop.condition_node)) {
            StringID type_id = evaluate_expression(loop.condition_node, func_name);
            if (is_valid(type_id) && type_id != type_registry_.get_bool()) {
                report_error(func_name, "While condition must be bool", loop.condition_node);
            }
        } else if (is_valid(loop.condition_id)) {
            StringID type_id = symbol_table_.lookup(loop.condition_id);

            if (type_id == kInvalidStringID) {
                report_error(func_name, "Undefined variable in while condition");
            } else if (type_id != type_registry_.get_bool()) {
                report_error(func_name, "While condition must be bool");
            }
        }
    }
}

void TypeChecker::check_for_loops(StringID func_name, const std::vector<ForInfo>& for_loops) {
    for (const auto& loop : for_loops) {
        if (!ts_node_is_null(loop.condition_node)) {
            StringID type_id = evaluate_expression(loop.condition_node, func_name);
            if (is_valid(type_id) && type_id != type_registry_.get_bool()) {
                report_error(func_name, "For condition must be bool", loop.condition_node);
            }
        }
    }
}

std::string_view TypeChecker::get_node_text(TSNode node) const {
    if (ts_node_is_null(node)) return "";
    uint32_t start = ts_node_start_byte(node);
    uint32_t end   = ts_node_end_byte(node);
    return source_.substr(start, end - start);
}


StringID TypeChecker::evaluate_number(TSNode node) {
    std::string_view text = get_node_text(node); // ノードの文字列を取得
    if (text.find('.') != std::string_view::npos) {
        return interner_.Intern("f32");
    }
    return interner_.Intern("i32");
}

StringID TypeChecker::evaluate_identifier(TSNode node, StringID func_name) {
    std::string_view name = get_node_text(node);

    // true / false リテラルのサポート
    if (name == "true" || name == "false") {
        return interner_.Intern("bool");
    }

    StringID var_name_id = get_node_string_id(node);
    StringID var_type_id = symbol_table_.lookup(var_name_id);

    if (!is_valid(var_type_id) && active_entity_idx_.has_value()) {
        var_type_id = find_entity_own_field(*active_entity_idx_, var_name_id);
    }

    if (!is_valid(var_type_id)) {
        report_error(func_name, "Undefined variable: " + std::string(interner_.GetString(var_name_id)), node);
        return kInvalidStringID;
    }

    return var_type_id;
}

StringID TypeChecker::evaluate_binary(TSNode node, StringID func_name) {
    // Tree-sitter の binary_expression は通常 [左辺, 演算子, 右辺] の3つの子を持つ
    TSNode left_node  = ts_node_child(node, 0);
    TSNode op_node    = ts_node_child(node, 1);
    TSNode right_node = ts_node_child(node, 2);

    StringID left_type  = evaluate_expression(left_node, func_name);
    StringID right_type = evaluate_expression(right_node, func_name);

    // エラーがすでに起きていれば早期リターン
    if (!is_valid(left_type) || !is_valid(right_type)) {
        return kInvalidStringID;
    }

    std::string_view op = get_node_text(op_node);

    // 算術演算 (+, -, *, /)
    if (op == "+" || op == "-" || op == "*" || op == "/") {
        if (left_type != right_type) {
            report_error(func_name,
                         "Type mismatch in arithmetic operation (" +
                             std::string(interner_.GetString(left_type)) + " vs " +
                             std::string(interner_.GetString(right_type)) + ")",
                         node);
            return kInvalidStringID;
        }
        return left_type; // 例: int32 + int32 -> int32
    }
    // 比較演算 (==, !=, <, >, <=, >=)
    else if (op == "==" || op == "!=" || op == "<" || op == ">" || op == "<=" || op == ">=") {
        if (left_type != right_type) {
            report_error(func_name,
                         "Type mismatch in comparison (" +
                             std::string(interner_.GetString(left_type)) + " vs " +
                             std::string(interner_.GetString(right_type)) + ")",
                         node);
            return kInvalidStringID;
        }
        return interner_.Intern("bool");
    }
    // 論理演算 (&&, ||)
    else if (op == "&&" || op == "||") {
        StringID bool_id = interner_.Intern("bool");
        if (left_type != bool_id || right_type != bool_id) {
            report_error(func_name, "Operands of '&&' / '||' must be bool", node);
            return kInvalidStringID;
        }
        return bool_id;
    }

    else if (op == "%") {
        StringID int32_id = type_registry_.get_int32();
        if (left_type != int32_id || right_type != int32_id) {
            report_error(func_name, "Operands of '%' must be i32", node);
            return kInvalidStringID;
        }
        return int32_id;
    }

    return kInvalidStringID;
}

void TypeChecker::check_assignments(StringID func_name, const std::vector<AssignmentInfo>& assignments) {
    for (const auto& assign : assignments) {
        const auto prev_entity = active_entity_idx_;
        if (is_valid(assign.entity_id)) {
            active_entity_idx_ = find_entity(assign.entity_id);
        }

        std::string_view left_kind = ts_node_type(assign.left_node);
        StringID target_type = kInvalidStringID;

        if (left_kind == "identifier") {
            StringID var_name_id = get_node_string_id(assign.left_node);

            const Symbol* sym = symbol_table_.lookup_symbol(var_name_id);
            if (!sym) {
                if (active_entity_idx_.has_value()) {
                    target_type = find_entity_own_field(*active_entity_idx_, var_name_id);
                }
                if (!is_valid(target_type)) {
                    report_error(func_name, "Undefined variable: " + std::string(interner_.GetString(var_name_id)), assign.left_node);
                    active_entity_idx_ = prev_entity;
                    continue;
                }
            } else {
                if (!sym->is_mutable) {
                    report_error(func_name, "Cannot assign to immutable variable: " + std::string(interner_.GetString(var_name_id)), assign.left_node);
                }
                target_type = sym->type_id;
            }

        } else if (left_kind == "member_expression") {
            TSNode   obj_node = ts_node_child_by_field_name(assign.left_node, "object", 6);
            StringID obj_id   = get_node_string_id(obj_node);
            const Symbol* sym = symbol_table_.lookup_symbol(obj_id);
            if (sym != nullptr && find_struct(sym->type_id) != nullptr && !sym->is_mutable) {
                report_error(func_name,
                             "Cannot assign to field of immutable struct variable: " +
                                 std::string(interner_.GetString(obj_id)),
                             assign.left_node);
            }
            target_type = evaluate_member(assign.left_node, func_name);

        } else if (left_kind == "index_expression") {
            target_type = evaluate_index(assign.left_node, func_name);

        } else {
            report_error(func_name, "Invalid assignment target", assign.left_node);
            active_entity_idx_ = prev_entity;
            continue;
        }

        std::string_view op = get_node_text(assign.op_node);

        if (op != "=") {
            if (!is_arithmetic_type(target_type)) {
                report_error(func_name, "Compound assignment operator requires arithmetic type", assign.op_node);
            }
        }

        StringID right_type = evaluate_expression(assign.right_node, func_name);
        if (is_valid(target_type) && is_valid(right_type) && target_type != right_type) {
            report_error(func_name,
                         "Type mismatch in assignment (expected " +
                             std::string(interner_.GetString(target_type)) + ", got " +
                             std::string(interner_.GetString(right_type)) + ")",
                         assign.right_node);
        }
        active_entity_idx_ = prev_entity;
    }
}

void TypeChecker::check_return_statements(StringID                       func_name,
                                          StringID                       expected_return_type,
                                          StringID                       expected_error_type,
                                          const std::vector<ReturnInfo>& return_stmts) {

    bool is_void = (expected_return_type == interner_.Intern("void")) || !is_valid(expected_return_type);

    for (const auto& ret : return_stmts) {

        if (is_void) {
            if (ret.has_value()) {
                StringID actual_type = evaluate_expression(ret.value_node, func_name);
                if (!is_valid(expected_error_type) || actual_type != expected_error_type) {
                    report_error(func_name, "Cannot return a value from void function", ret.value_node);
                }
            }

        } else {
            if (!ret.has_value()) {
                report_error(func_name, "Non-void function must return a value");
            } else {
                // 2. 値があるなら型を計算してチェック
                StringID actual_type = evaluate_expression(ret.value_node, func_name);
                if (is_valid(actual_type) && actual_type != expected_return_type &&
                    (!is_valid(expected_error_type) || actual_type != expected_error_type)) {
                    report_error(func_name, "Return type mismatch", ret.value_node);
                }
            }
        }
    }

}

StringID TypeChecker::evaluate_expression(TSNode expr_node, StringID func_name) {
    // 1. nullノードのガード
    if (ts_node_is_null(expr_node)) {
        return kInvalidStringID;
    }

    // 2. ノードの種類を取得
    std::string_view node_type = ts_node_type(expr_node);

    // 3. 種類ごとに処理を振り分け（ディスパッチ）
    if (node_type == "number") {
        // 数値リテラル (例: 10, 3.14)
        return evaluate_number(expr_node);
    }
    else if (node_type == "identifier") {
        // 変数参照 (例: speed, hp)
        return evaluate_identifier(expr_node, func_name);
    }
    else if (node_type == "binary_expression") {
        // 二項演算 (例: a + b, x > 0)
        return evaluate_binary(expr_node, func_name);
    }
    else if (node_type == "unary_expression") {
        // 単項演算 (例: not is_active, -x)
        return evaluate_unary(expr_node, func_name);
    } else if (node_type == "cast_expression") {
        // 明示的型キャスト (例: x as f32)
        return evaluate_cast(expr_node, func_name);
    } else if (node_type == "call_expression") {
        return evaluate_call(expr_node, func_name);
    } else if (node_type == "try_expression") {
        return evaluate_try(expr_node, func_name);
    } else if (node_type == "member_expression") {
        return evaluate_member(expr_node, func_name);
    } else if (node_type == "struct_literal") {
        return evaluate_struct_literal(expr_node, func_name);
    } else if (node_type == "array_literal") {
        return evaluate_array_literal(expr_node, func_name);
    } else if (node_type == "index_expression") {
        return evaluate_index(expr_node, func_name);
    } else if (node_type == "parenthesized_expression") {
        TSNode inner_expr = ts_node_named_child(expr_node, 0);
        return evaluate_expression(inner_expr, func_name);
    }

    // 未対応の式ノードの場合
    report_error(func_name, "Unsupported expression type");
    return kInvalidStringID;
}

StringID TypeChecker::evaluate_unary(TSNode node, StringID func_name) {
    // unary_expression は [ "not" | "-", オペランド ]
    TSNode           op_node      = ts_node_child(node, 0);
    std::string_view op_text      = get_node_text(op_node);
    TSNode           operand_node = ts_node_child(node, 1);
    StringID         operand_type = evaluate_expression(operand_node, func_name);
    if (!is_valid(operand_type)) {
        return kInvalidStringID;
    }

    if (op_text == "-") {
        if (!is_arithmetic_type(operand_type)) {
            report_error(func_name,
                         "Operand of unary '-' must be i32 or f32 (got " +
                             std::string(interner_.GetString(operand_type)) + ")",
                         operand_node);
            return kInvalidStringID;
        }
        return operand_type;
    }

    StringID bool_id = interner_.Intern("bool");
    if (operand_type != bool_id) {
        report_error(func_name,
                     "Operand of 'not' must be bool (got " + std::string(interner_.GetString(operand_type)) + ")",
                     operand_node);
        return kInvalidStringID;
    }
    return bool_id;
}

StringID TypeChecker::evaluate_cast(TSNode node, StringID func_name) {
    TSNode value_node = ts_node_child_by_field_name(node, "value", 5);
    TSNode type_node  = ts_node_child_by_field_name(node, "type", 4);

    StringID src_type = evaluate_expression(value_node, func_name);
    StringID dst_type = get_node_string_id(type_node);

    if (!is_valid(src_type) || !is_valid(dst_type)) {
        return kInvalidStringID;
    }

    if (!type_registry_.is_builtin(dst_type)) {
        report_error(func_name,
                     "Unknown cast target type: " + std::string(interner_.GetString(dst_type)),
                     type_node);
        return kInvalidStringID;
    }

    if (!is_arithmetic_type(src_type) || !is_arithmetic_type(dst_type)) {
        report_error(func_name,
                     "Unsupported cast from " + std::string(interner_.GetString(src_type)) +
                         " to " + std::string(interner_.GetString(dst_type)) +
                         " (only i32 <-> f32 is supported)",
                     node);
        return kInvalidStringID;
    }

    return dst_type;
}

StringID TypeChecker::evaluate_call(TSNode node, StringID func_name) {
    // 1. 呼び出し先関数名を取得して辞書を検索
    TSNode fn_node = ts_node_child_by_field_name(node, "function", 8);
    StringID target_func_id = get_node_string_id(fn_node);

    auto it = function_signatures_.find(target_func_id);
    if (it == function_signatures_.end()) {
        report_error(func_name, "Undefined function: " + std::string(interner_.GetString(target_func_id)), fn_node);
        return kInvalidStringID;
    }

    const auto& sig = it->second;
    // 2. 引数リストと個数のチェック
    TSNode args_node = ts_node_child_by_field_name(node, "arguments", 9);
    uint32_t actual_arg_count = ts_node_named_child_count(args_node);
    uint32_t expected_arg_count = static_cast<uint32_t>(sig.parameter_types.size());
    if (actual_arg_count != expected_arg_count) {
        report_error(func_name,
                     "Function argument count mismatch (expected " +
                         std::to_string(expected_arg_count) + ", got " +
                         std::to_string(actual_arg_count) + ")",
                     args_node);
        return kInvalidStringID;
    }
    // 3. 各引数の型チェック
    bool has_error = false;
    for (uint32_t i = 0; i < actual_arg_count; ++i) {
        TSNode arg_node = ts_node_named_child(args_node, i);
        StringID actual_type = evaluate_expression(arg_node, func_name);
        StringID expected_type = sig.parameter_types[i];
        if (!is_valid(actual_type) || actual_type != expected_type) {
            std::string msg = "Function argument type mismatch (expected " +
                              std::string(interner_.GetString(expected_type));
            if (is_valid(actual_type)) {
                msg += ", got " + std::string(interner_.GetString(actual_type));
            }
            msg += ")";
            report_error(func_name, msg, arg_node);
            has_error = true;
        }
    }
    if (has_error) {
        return kInvalidStringID;
    }
    if (is_valid(sig.error_type_id) && !in_try_expr_) {
        report_error(func_name, "Function returning error union must be called with 'try'", node);
        return kInvalidStringID;
    }
    // 4.関数の戻り値型を返す
    return sig.return_type_id;
};

StringID TypeChecker::evaluate_try(TSNode node, StringID func_name) {
    TSNode expr_node = ts_node_child_by_field_name(node, "expr", 4);
    if (ts_node_is_null(expr_node)) {
        return kInvalidStringID;
    }
    if (std::string_view(ts_node_type(expr_node)) != "call_expression") {
        report_error(func_name, "'try' requires a function call expression", expr_node);
        return kInvalidStringID;
    }

    TSNode   fn_node = ts_node_child_by_field_name(expr_node, "function", 8);
    StringID fn_id   = get_node_string_id(fn_node);
    auto     it      = function_signatures_.find(fn_id);
    if (it == function_signatures_.end() || !is_valid(it->second.error_type_id)) {
        report_error(func_name, "'try' requires a function returning an error union", expr_node);
        return kInvalidStringID;
    }

    if (!is_valid(active_func_error_type_id_) || active_func_error_type_id_ != it->second.error_type_id) {
        report_error(func_name, "Error type mismatch in 'try' propagation", node);
    }

    const bool prev_in_try = in_try_expr_;
    in_try_expr_           = true;
    StringID res_type      = evaluate_call(expr_node, func_name);
    in_try_expr_           = prev_in_try;
    return res_type;
}

const StructInfo* TypeChecker::find_struct(StringID name_id) const {
    for (size_t i = 0; i < structs_.size(); ++i) {
        if (structs_[i].name_id == name_id) {
            return &structs_[i];
        }
    }
    return nullptr;
}

StringID TypeChecker::evaluate_struct_literal(TSNode node, StringID func_name) {
    TSNode   type_node = ts_node_child_by_field_name(node, "type", 4);
    StringID struct_id = get_node_string_id(type_node);
    const StructInfo* struct_info = find_struct(struct_id);
    if (struct_info == nullptr) {
        report_error(func_name, "Undefined struct: " + std::string(interner_.GetString(struct_id)), type_node);
        return kInvalidStringID;
    }

    const size_t field_count = struct_info->fields.size();
    std::vector<uint8_t> initialized(field_count, 0);
    bool has_error = false;

    uint32_t child_count = ts_node_named_child_count(node);
    for (uint32_t i = 0; i < child_count; ++i) {
        TSNode child = ts_node_named_child(node, i);
        if (std::string_view(ts_node_type(child)) != "struct_field_init") {
            continue;
        }
        TSNode   f_name_node = ts_node_child_by_field_name(child, "name", 4);
        TSNode   f_val_node  = ts_node_child_by_field_name(child, "value", 5);
        StringID f_name_id   = get_node_string_id(f_name_node);
        StringID val_type    = evaluate_expression(f_val_node, func_name);

        size_t found_idx = field_count;
        for (size_t f = 0; f < field_count; ++f) {
            if (struct_info->fields[f].name_id == f_name_id) {
                found_idx = f;
                break;
            }
        }
        if (found_idx == field_count) {
            report_error(func_name,
                         "Unknown struct field: " + std::string(interner_.GetString(f_name_id)),
                         f_name_node);
            has_error = true;
            continue;
        }
        if (initialized[found_idx] != 0) {
            report_error(func_name,
                         "Duplicate struct field initializer: " + std::string(interner_.GetString(f_name_id)),
                         f_name_node);
            has_error = true;
            continue;
        }
        initialized[found_idx] = 1;
        StringID expected_type = struct_info->fields[found_idx].type_id;
        if (is_valid(val_type) && val_type != expected_type) {
            report_error(func_name,
                         "Struct field type mismatch (expected " +
                             std::string(interner_.GetString(expected_type)) + ", got " +
                             std::string(interner_.GetString(val_type)) + ")",
                         f_val_node);
            has_error = true;
        }
    }

    for (size_t f = 0; f < field_count; ++f) {
        if (initialized[f] == 0) {
            report_error(func_name,
                         "Missing struct field initializer: " +
                             std::string(interner_.GetString(struct_info->fields[f].name_id)),
                         node);
            has_error = true;
        }
    }

    return has_error ? kInvalidStringID : struct_id;
}

std::optional<uint32_t> TypeChecker::find_component(StringID name_id) const {
#if defined(AXIOM_HAS_PRIVATE_CORE)
    for (uint32_t i = 0; i < comp_registry_.names.size(); ++i) {
        if (comp_registry_.names[i] == name_id) {
            return i;
        }
    }
    return std::nullopt;
#else
    (void)name_id;
    return std::nullopt;
#endif
}

StringID TypeChecker::evaluate_member(TSNode node, StringID func_name) {
    TSNode obj_node = ts_node_child_by_field_name(node, "object", 6);
    TSNode prop_node = ts_node_child_by_field_name(node, "property", 8);

    StringID target_obj_id = get_node_string_id(obj_node);
    StringID target_prop_id = get_node_string_id(prop_node);

    if (has_error_type(error_table_, interner_.GetString(target_obj_id))) {
        const uint32_t tag = find_error_tag(error_table_, interner_.GetString(target_obj_id), interner_.GetString(target_prop_id));
        if (tag == 0) {
            report_error(func_name,
                         "Unknown error variant: " + std::string(interner_.GetString(target_prop_id)),
                         prop_node);
            return kInvalidStringID;
        }
        return target_obj_id;
    }

    StringID local_type_id = symbol_table_.lookup(target_obj_id);
    if (is_valid(local_type_id)) {
        const StructInfo* struct_info = find_struct(local_type_id);
        if (struct_info == nullptr) {
            report_error(func_name,
                         "Member access on non-struct variable: " +
                             std::string(interner_.GetString(target_obj_id)),
                         obj_node);
            return kInvalidStringID;
        }
        for (const auto& f : struct_info->fields) {
            if (f.name_id == target_prop_id) {
                return f.type_id;
            }
        }
        report_error(func_name,
                     "Field not found: " + std::string(interner_.GetString(target_prop_id)),
                     prop_node);
        return kInvalidStringID;
    }

#if defined(AXIOM_HAS_PRIVATE_CORE)
    auto comp_idx = find_component(target_obj_id);

    if (!comp_idx) {
        report_error(func_name, "Undefined component: " + std::string(interner_.GetString(target_obj_id)));
        return kInvalidStringID;
    }

    if (active_entity_idx_.has_value() && !entity_has_component(*active_entity_idx_, target_obj_id)) {
        report_error(func_name, "Component does not belong to entity in forEach");
    }

    uint32_t start = comp_registry_.field_starts[*comp_idx];
    uint32_t count = comp_registry_.field_counts[*comp_idx];

    for (uint32_t i = start; i < start + count; ++i) {
        if (comp_registry_.field_names[i] == target_prop_id) {
            return comp_registry_.field_types[i];
        }
    }

    report_error(func_name, "Field not found: " + std::string(interner_.GetString(target_prop_id)));
    return kInvalidStringID;
#else
    report_error(func_name, "Member access requires Axiom Private Core (ECS)", node);
    return kInvalidStringID;
#endif
}

StringID TypeChecker::evaluate_array_literal(TSNode literal_node, StringID func_name) {
    uint32_t count = ts_node_named_child_count(literal_node);

    if (count == 0) {
        return interner_.Intern("[]");
    }

    TSNode first_node = ts_node_named_child(literal_node, 0);
    StringID first_type = evaluate_expression(first_node, func_name);
    if (!is_valid(first_type)) {
        return kInvalidStringID;
    }

    for (uint32_t i = 1; i < count; ++i) {
        TSNode elem_node = ts_node_named_child(literal_node, i);
        StringID elem_type = evaluate_expression(elem_node, func_name);

        if (!is_valid(elem_type)) {
            return kInvalidStringID;
        }

        if (elem_type != first_type) {
            report_error(func_name, "Array element type mismatch");
            return kInvalidStringID;
        }
    }

    std::string elem_type_str = std::string(interner_.GetString(first_type));
    std::string array_type_str = "[" + elem_type_str + "; " + std::to_string(count) + "]";
    return interner_.Intern(array_type_str);
}

bool TypeChecker::is_array_type(StringID type_id) const {
    std::string_view type_str = interner_.GetString(type_id);

    // 通常の配列: "[int32; 3]"
    if (type_str.starts_with('[') && type_str.ends_with(']')) {
        return true;
    }
    // SoA / AoS 配列: "soa [Position; 1000]" / "aos [Position; 4]"
    if ((type_str.starts_with("soa [") || type_str.starts_with("aos [")) && type_str.ends_with(']')) {
        return true;
    }
    return false;
}

StringID TypeChecker::evaluate_index(TSNode node, StringID func_name) {
    TSNode array_node = ts_node_child_by_field_name(node, "array", 5);
    TSNode index_node = ts_node_child_by_field_name(node, "index", 5);

    StringID array_type = evaluate_expression(array_node, func_name);
    StringID index_type = evaluate_expression(index_node, func_name);
    if (!is_valid(array_type) || !is_valid(index_type)) {
        return kInvalidStringID;
    }

    if (!is_array_type(array_type)) {
        report_error(func_name, "Cannot index non-array type", array_node);
        return kInvalidStringID;
    }

    if (index_type != type_registry_.get_int32()) {
        report_error(func_name, "Array index must be an integer", index_node);
        return kInvalidStringID;
    }

    return extract_element_type(array_type);
}

StringID TypeChecker::extract_element_type(StringID array_type_id) const {
    std::string_view type_str = interner_.GetString(array_type_id);

    // '[' と ';' の位置を見つける
    size_t start = type_str.find('[');
    size_t end   = type_str.find(';');

    if (start != std::string_view::npos && end != std::string_view::npos && start < end) {
        // '[' と ';' の間を切り出す
        std::string_view elem_view = type_str.substr(start + 1, end - (start + 1));

        // 前後の余分な空白を除去（トリム）
        while (!elem_view.empty() && elem_view.front() == ' ') {
            elem_view.remove_prefix(1);
        }
        while (!elem_view.empty() && elem_view.back() == ' ') {
            elem_view.remove_suffix(1);
        }

        return interner_.Intern(elem_view);
    }

    return kInvalidStringID;
}

bool TypeChecker::is_arithmetic_type(StringID type_id) const {
    // 整数型 または 浮動小数点型なら true
    return type_id == type_registry_.get_int32() ||
           type_id == type_registry_.get_float32();
}

void TypeChecker::check_loop_controls(StringID func_name, const std::vector<LoopControlInfo>& loop_controls) {
    for (const auto& ctrl : loop_controls) {
        std::string stmt_name = ctrl.is_break ? "break" : "continue";

        if (!ctrl.in_while_loop && !ctrl.in_foreach_loop) {
            report_error(func_name, stmt_name + " statement outside of loop", ctrl.node);
        } else if (ctrl.in_foreach_loop && ctrl.is_break) {
            report_error(func_name, "break is not allowed inside forEach loop", ctrl.node);
        }
    }
}

} // namespace axiom