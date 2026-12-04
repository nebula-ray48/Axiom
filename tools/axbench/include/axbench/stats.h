#pragma once

#include "types.h"

#include <span>
#include <string_view>

namespace axbench {

/// 複数回の RunSample から min / median / mean 等を集計する。
[[nodiscard]] BackendStats summarize_samples(Backend                    backend,
                                             std::span<const RunSample> samples);

/// 全バックエンドが成功し、かつ標準出力が完全一致しているか判定する。
[[nodiscard]] bool check_outputs_match(std::span<const BackendStats> backends);

/// 1 ファイル分の統計と一致判定を FileBenchResult にまとめる。
[[nodiscard]] FileBenchResult build_file_result(std::string_view              file_path,
                                                std::span<const BackendStats> backends);

}  // namespace axbench
