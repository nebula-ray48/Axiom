# Axiom 開発・ビルド・テスト手順書（自力運用フロー）

AI を使わずに手元で「編集 → ビルド → テスト → 実機確認 → コミット」を回すためのクイックリファレンスです。

---

## 1. ビルド＆テスト（基本コマンド）

プロジェクトルート（`/Users/sakakibarayuto/nexa`）で実行します。

### 全テスト実行（増分ビルド込み）
```bash
./scripts/shell/test.sh
```
- 失敗時のみ詳細ログが出ます。全ログを見たい場合：
```bash
VERBOSE=1 ./scripts/shell/test.sh
```

### 特定のテストだけ高速に回す（ビルド込み）
`test.sh` にフィルタ文字列を渡すと `*<引数>*` で GoogleTest を絞って実行します。
```bash
./scripts/shell/test.sh TypeCheckerTest
./scripts/shell/test.sh Lsp
./scripts/shell/test.sh Arm64AsmEmitterTest
./scripts/shell/test.sh VoidHelperWithoutExplicitReturn
```

---

## 2. 文法変更時の Tree-sitter 再生成

`grammar/tree-sitter-axiom/grammar.js` を編集したときは、ビルド前に必ずパーサを再生成します。

```bash
cd grammar/tree-sitter-axiom && tree-sitter generate
```

続けてプロジェクトルートに戻ってビルド＆テスト：
```bash
cd ../.. && ./scripts/shell/test.sh
```

> **VSCode 拡張を使っている場合**
> `./build/lsp/axiom-lsp` が再ビルドされると VSCode 拡張（`editors/vscode-axiom/extension.js`）が更新を検知して LSP を自動再起動します。もし追従しない場合はコマンドパレットから **`Axiom: Restart Language Server`** を実行してください。

---

## 3. `.ax` ファイルの実動作確認（`axc`）

テストが通ったら、`examples/fact.ax` 等で全バックエンドの挙動を揃えて確認します。

```bash
# 1. 静的解析・型検査のみ
./build/compiler/driver/axc check examples/fact.ax

# 2. IR インタープリタ (VM)
./build/compiler/driver/axc vm examples/fact.ax

# 3. ARM64 JIT（最適化なし / あり）
./build/compiler/driver/axc run examples/fact.ax
./build/compiler/driver/axc run -O examples/fact.ax

# 4. AOT ネイティブバイナリ生成＆実行
./build/compiler/driver/axc build -O -o /tmp/fact_aot examples/fact.ax
/tmp/fact_aot
echo "exit=$?"
rm -f /tmp/fact_aot
```

> **注意**: `vm` / `run` は `main()` の戻り値を標準出力に表示してプロセス終了コード `0` で返します。AOT バイナリ（`build`）は `main()` の戻り値をそのまま OS の終了コード（`echo "exit=$?"`）として返します。

---

## 4. 新構文・新機能を自力で足すときのチェックリスト

上から順に 1 ステップずつ進めて、その都度 `./scripts/shell/test.sh <フィルタ>` を回すのが最短です。

1. **文法 (`grammar/tree-sitter-axiom/grammar.js`)**
   - ルール追加後、`cd grammar/tree-sitter-axiom && tree-sitter generate`
   - 必要なら `grammar/tree-sitter-axiom/queries/highlights.scm`・`editors/vscode-axiom/syntaxes/axiom.tmLanguage.json` も更新
2. **AST 解析 (`compiler/frontend/src/syntax/analyzer.cpp`, `.h`)**
   - `Analyzer` で新ノードからフィールド・型・式を取り出して `FunctionInfo` 等へ格納
   - **ここで一旦テスト**: `./scripts/shell/test.sh Analyzer`
3. **型検査 (`compiler/frontend/src/sema/type_checker.cpp`, `type_system.h`)**
   - `TypeChecker` で型ルール・エラーメッセージを実装
   - **ここで一旦テスト**: `./scripts/shell/test.sh TypeChecker`
4. **IR 生成 (`compiler/private/src/ir/ir_builder.cpp`)**
   - IR 命令へローワリング（既存命令で足りなければ `ir.h` / `ir_verifier.cpp` / `ir_vm.cpp` / JIT / AOT へ拡張）
   - **ここで一旦テスト**: `./scripts/shell/test.sh IrBuilder` → `IrVm` → `Arm64NaiveJit` → `Arm64AsmEmitter`
5. **LSP（必要時）(`lsp/src/language_service.cpp`)**
   - キーワード補完配列（`kKeywords`）やシンボル解析・ホバーを更新
   - **ここで一旦テスト**: `./scripts/shell/test.sh Lsp`

---

## 5. コミット時の注意（2 リポジトリ構成）

このワークスペースは**ルートリポジトリ**と**`compiler/private`**が独立した Git リポジトリになっています。両方に変更がある場合はそれぞれコミットします。

```bash
# 状態確認
git status -sb
git -C compiler/private status -sb

# compiler/private 側のコミット（先に）
git -C compiler/private add -u
git -C compiler/private commit -m "feat(...): ..."

# ルートリポジトリ側のコミット（docs/ などを残したい場合は対象ファイルを指定 or add -u）
git add -u
git commit -m "feat(...): ..."
```
