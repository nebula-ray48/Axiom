# 設計ドキュメント (`docs/design`)

Axiom の設計メモと図（画像・`.excalidraw` 等）を保管する場所です。

- **公開側（Open-Core / Frontend / 言語仕様）**: `docs/design/`
- **クローズドコア側（Private Core: IR / JIT / ARM64 / ECS Core）**: `compiler/private/docs/design/`

## 基本ワークフロー（4 ボックス法）
1. 図を手書き（フリーボード / iPad / Excalidraw 等）で描き、`diagrams/` に PNG / SVG / `.excalidraw` として保存する。
2. `TEMPLATE.md` をコピーして新しい設計ファイルを作り、Box 1〜4 と図リンクを埋める。
3. Box 1〜4 が固まってから実装ファイル（`.h` / `.cpp`）へ起こす。
