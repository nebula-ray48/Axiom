#pragma once

#include "types.h"

#include <span>

namespace axbench {

/// 1 ファイル分の計測テーブルと 4 系統一致判定を表示する。
void print_file_result(const FileBenchResult& result);

/// ベースライン比較の差分一覧を表示する。
void print_regressions(std::span<const RegressionDiff> diffs);

/// 全体の最終サマリ（成功/失敗数、リグレッション数）を表示する。
void print_summary(std::span<const FileBenchResult> results,
                   std::span<const RegressionDiff>  diffs);

}  // namespace axbench
