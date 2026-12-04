#pragma once

#include "types.h"

#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace axbench {

/// 指定した .ax ファイルを 1 回だけ実行し、時間・終了コード・標準出力を計測する。
[[nodiscard]] RunSample run_once(std::string_view axc_path,
                                   std::string_view ax_file,
                                   Backend          backend);

/// ウォームアップ後に measure_runs 回計測し、計測分の RunSample 配列を返す。
[[nodiscard]] std::vector<RunSample> run_backend_series(std::string_view axc_path,
                                                          std::string_view ax_file,
                                                          Backend          backend,
                                                          uint32_t         warmup_runs,
                                                          uint32_t         measure_runs);

/// 渡されたファイル／ディレクトリ一覧から .ax ファイルのパスを再帰的に収集する。
[[nodiscard]] std::vector<std::string> collect_ax_files(std::span<const std::string> targets);

}  // namespace axbench
