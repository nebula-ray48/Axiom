#!/usr/bin/env bash

set -euo pipefail

# どこから実行されてもプロジェクトルートに移動する
SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
PROJECT_ROOT="$(cd "${SCRIPT_DIR}/../.." && pwd)"
cd "${PROJECT_ROOT}"

# 初回（または build ディレクトリ未構成時）は自動で Configure を実行
if [ ! -f "build/CMakeCache.txt" ]; then
    echo "⚙️  CMake Configure (preset: default) を実行しています..."
    cmake --preset default
fi

# 増分ビルド（VERBOSE=1 以外はエラー時のみ要点を日本語ヒント付きで表示）
echo "🔨 ビルド中..."
if [ "${VERBOSE:-0}" = "1" ]; then
    cmake --build --preset default
else
    build_log="$(mktemp)"
    trap 'rm -f "${build_log}"' EXIT
    if ! cmake --build --preset default > "${build_log}" 2>&1; then
        echo "❌ ビルドエラー（最初の重要箇所のみ表示。全ログ: VERBOSE=1 ./scripts/shell/test.sh）"
        python3 - "${build_log}" "${PROJECT_ROOT}/" <<'PY'
import re, sys, pathlib

lines = pathlib.Path(sys.argv[1]).read_text(errors="replace").splitlines()
root = sys.argv[2]

hints = [
    ("use of undeclared identifier", "ヒント: 未定義の変数名・関数名です（綴りミスや宣言漏れ）"),
    ("no member named", "ヒント: 構造体・クラスにそのメンバが存在しません（メンバ名確認）"),
    ("no matching function", "ヒント: 関数の引数の型または数が合っていません"),
    ("no matching member function", "ヒント: メンバ関数の引数の型または数が合っていません"),
    ("expected ';'", "ヒント: 行末のセミコロン ';' が抜けています"),
    ("expected ')'", "ヒント: 閉じカッコ ')' が抜けています"),
    ("expected '}'", "ヒント: 閉じ波カッコ '}' が抜けています"),
    ("cannot initialize", "ヒント: 代入・初期化の型が一致していません"),
    ("invalid operands to binary expression", "ヒント: 演算子の左右の型が合っていません（const char* 同士の == 等）"),
    ("unused variable", "ヒント: 宣言した変数が使われていません（-Werror 対象）"),
    ("unused parameter", "ヒント: 引数が使われていません（不要なら削除または (void)引数;）"),
    ("redefinition of", "ヒント: 同じ名前が二重に定義されています"),
    ("Undefined symbols", "ヒント: リンクエラーです（.h に書いた関数の実装が .cpp にない等）"),
]

shown = 0
max_errors = 5
i = 0
while i < len(lines) and shown < max_errors:
    line = lines[i]
    if ": error:" in line or ": fatal error:" in line or "Undefined symbols" in line:
        short = line.replace(root, "")
        print(f"\n[{shown + 1}] {short}")
        for j in range(1, 3):
            if i + j < len(lines):
                nxt = lines[i + j]
                if ": error:" in nxt or ": note:" in nxt or nxt.startswith("["):
                    break
                print(f"    {nxt}")
        low = line.lower()
        for pat, hint in hints:
            if pat.lower() in low:
                print(f"    👉 {hint}")
                break
        shown += 1
    i += 1

if shown == 0:
    print("\n".join(lines[-20:]))
PY
        exit 1
    fi
    rm -f "${build_log}"
    trap - EXIT
fi

# テストまたは CLI の実行
if [ $# -eq 0 ]; then
    echo "🧪 全テストを実行中..."
    if [ "${VERBOSE:-0}" = "1" ]; then
        ctest --preset default
    else
        log_file="$(mktemp)"
        trap 'rm -f "${log_file}"' EXIT
        if ctest --preset default > "${log_file}" 2>&1; then
            passed_line="$(grep "tests passed" "${log_file}" | sed 's/^[[:space:]]*//')"
            time_val="$(grep "Total Test time" "${log_file}" | awk -F'= ' '{print $2}' | sed 's/^[[:space:]]*//')"
            echo "✅ ${passed_line} (${time_val})"
        else
            echo "❌ テスト失敗（失敗箇所のみ表示。全ログ: VERBOSE=1 ./scripts/shell/test.sh）"
            python3 - "${log_file}" "${PROJECT_ROOT}/" <<'PY'
import sys, pathlib

lines = pathlib.Path(sys.argv[1]).read_text(errors="replace").splitlines()
root = sys.argv[2]

failed_blocks = []
for idx, line in enumerate(lines):
    s = line.replace(root, "")
    if "[  FAILED  ]" in s and "ms)" in s:
        print(f"❌ 失敗テスト: {s.strip()}")
    elif "Failure" in s or "Expected" in s or "Actual" in s or "Which is:" in s or "Value of:" in s:
        print(f"   {s.strip()}")
    elif "tests failed out of" in s:
        print(f"\n📊 集計: {s.strip()}")
PY
            exit 1
        fi
    fi
elif [ "$1" = "run" ]; then
    shift
    echo "🚀 axc を実行中..."
    ./build/compiler/driver/axc "$@"
else
    echo "🔍 フィルタ付きテストを実行中: *$1*"
    if [ "${VERBOSE:-0}" = "1" ]; then
        ./build/tests/axiom-test --gtest_color=yes --gtest_filter="*$1*"
    else
        ./build/tests/axiom-test --gtest_color=yes --gtest_brief=1 --gtest_filter="*$1*"
    fi
fi
