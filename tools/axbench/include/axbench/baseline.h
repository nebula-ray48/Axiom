#pragma once

#include "types.h"

#include <span>
#include <string_view>
#include <vector>

namespace axbench {

/// ベースラインファイルから過去の記録を読み込む（ファイル不在時は false）。
[[nodiscard]] bool load_baseline(std::string_view             path,
                                 std::vector<BaselineRecord>& out_records);

/// 今回の計測結果をベースラインファイルへ書き出す。
[[nodiscard]] bool save_baseline(std::string_view               path,
                                 std::span<const FileBenchResult> results);

/// 今回の結果とベースラインを比較し、しきい値 (%) を超えた遅延を検出する。
[[nodiscard]] std::vector<RegressionDiff> compare_with_baseline(
    std::span<const FileBenchResult> results,
    std::span<const BaselineRecord>  baseline,
    double                           threshold_pct);

}  // namespace axbench
