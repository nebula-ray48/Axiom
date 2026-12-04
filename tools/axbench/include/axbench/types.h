#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace axbench {

/// 計測対象の実行バックエンド種別。
enum class Backend : uint8_t {
    Vm,
    Jit,
    JitOpt,
    AotOpt,
};

/// Backend を表示・保存用の短い文字列に変換する。
[[nodiscard]] constexpr std::string_view backend_name(Backend backend) noexcept {
    switch (backend) {
    case Backend::Vm:     return "vm";
    case Backend::Jit:    return "run";
    case Backend::JitOpt: return "run -O";
    case Backend::AotOpt: return "build -O";
    }
    return "unknown";
}

/// CLI 引数から組み立てる実行設定。
struct BenchConfig {
    std::string              axc_path { "./build/compiler/driver/axc" };
    std::vector<std::string> targets;                   // .ax ファイルまたはディレクトリのパス
    std::string              baseline_path;             // 空なら比較・保存しない
    uint32_t                 warmup_runs { 1 };         // 計測から除外するウォームアップ回数
    uint32_t                 measure_runs { 5 };        // 本番の計測回数
    double                   regression_threshold_pct { 10.0 }; // 遅延警告のしきい値 (%)
    bool                     update_baseline { false }; // true なら今回結果でベースラインを上書き保存
};

/// 1 回分のコマンド実行結果（生データ）。
struct RunSample {
    Backend     backend { Backend::Vm };
    bool        ok { false };           // 実行（AOT はビルド＋実行の両方）が正常終了したか
    int         exit_code { -1 };       // プロセス終了コード
    double      elapsed_ms { 0.0 };     // 実行時間 (ms)
    uint64_t    binary_bytes { 0 };     // AOT ビルド時のバイナリサイズ (bytes)
    std::string stdout_text;            // キャプチャした標準出力
};

/// 同一ファイル・同一 Backend を複数回計測した集計結果。
struct BackendStats {
    Backend     backend { Backend::Vm };
    bool        ok { false };
    int         exit_code { -1 };
    double      min_ms { 0.0 };
    double      median_ms { 0.0 };
    double      mean_ms { 0.0 };
    uint64_t    binary_bytes { 0 };
    std::string stdout_text;
};

/// 1 つの .ax ファイルに対する全バックエンドの結果と差分検証結果。
struct FileBenchResult {
    std::string               file_path;
    std::vector<BackendStats> backends;
    bool                      outputs_matched { false }; // 全バックエンドで標準出力が一致したか
};

/// ファイル保存・読み込み用のベースライン 1 件分。
struct BaselineRecord {
    std::string file_path;
    Backend     backend { Backend::Vm };
    double      median_ms { 0.0 };
    uint64_t    binary_bytes { 0 };
};

/// 前回ベースラインとの比較結果。
struct RegressionDiff {
    std::string file_path;
    Backend     backend { Backend::Vm };
    double      prev_ms { 0.0 };
    double      curr_ms { 0.0 };
    double      diff_pct { 0.0 };       // (curr - prev) / prev * 100
    bool        is_regression { false };
};

}  // namespace axbench
