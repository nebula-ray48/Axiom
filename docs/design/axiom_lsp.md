# axiom-lsp 設計メモ

- **対象ファイル**:
  - [json.h](file:///Users/sakakibarayuto/nexa/lsp/include/axiom/lsp/json.h) / [json.cpp](file:///Users/sakakibarayuto/nexa/lsp/src/json.cpp)
  - [transport.h](file:///Users/sakakibarayuto/nexa/lsp/include/axiom/lsp/transport.h) / [transport.cpp](file:///Users/sakakibarayuto/nexa/lsp/src/transport.cpp)
  - [language_service.h](file:///Users/sakakibarayuto/nexa/lsp/include/axiom/lsp/language_service.h) / [language_service.cpp](file:///Users/sakakibarayuto/nexa/lsp/src/language_service.cpp)
  - [server.h](file:///Users/sakakibarayuto/nexa/lsp/include/axiom/lsp/server.h) / [server.cpp](file:///Users/sakakibarayuto/nexa/lsp/src/server.cpp)
- **拡張クライアント**: [editors/vscode-axiom/](file:///Users/sakakibarayuto/nexa/editors/vscode-axiom/package.json)

---

## 1. つながり（誰から何をもらって、誰に何を渡すか）
- **上流（入力元）**: VSCode 拡張（`vscode-axiom`）から標準入力経由で届く LSP JSON-RPC メッセージ（ファイルの開閉・全文変更・補完位置・ホバー位置）
- **この部品の役割（1文）**: `.ax` ソーステキストを受け取り、既存の Tree-sitter / `Analyzer` / `TypeChecker` を使って構文・型エラー診断と ECS・型対応の補完候補／ホバー情報を JSON-RPC で返す
- **下流（出力先・利用先）**: VSCode 拡張（標準出力経由で `publishDiagnostics` 通知・`completion` 配列・`hover` を受け取りエディタ上に表示する）
- **やらないこと（責務外）**: IR 生成、最適化、JIT / AOT 機械語生成、Private Core への直接依存、ソースファイル自体の書き換え（フォーマットやリファクタリングは対象外）

---

## 2. 具体的な動きの例（状態のトレース）
- **例 1（リアルタイムエラー検出：`didOpen` / `didChange`）**:
  - ユーザーが `val x: int32 = 3.14;` と入力して保存または編集中に全文が送信される
  - Tree-sitter パースに構文エラーがなければ `Analyzer` + `TypeChecker` が走る
  - 既存の 1-based `SourceLocation` を LSP 仕様の **0-based 行・列**（範囲 1 以上）に変換し、`textDocument/publishDiagnostics` として通知する
- **例 2（ECS メンバー補完とホバー：`completion` / `hover`）**:
  - 同じファイルに `component Position { x: float32, y: float32 }` がある状態で、カーソル直前が `Position.` のとき、`x`（`float32`）と `y`（`float32`）を補完候補として返す
  - カーソル直前が `forEach ` や `spawn ` のときは、宣言済みの `entity` 名を優先候補として返す
  - `Position` や `Position.x` やローカル変数にホバーすると、定義されたフィールド一覧や型情報を返す
- **異常／途中のケース（入力途中の壊れた構文・未知のメソッド）**:
  - 構文途中のときは型検査へ進まず Tree-sitter の `ERROR` / `MISSING` ノード位置だけを診断として返し、絶対にクラッシュさせない
  - 補完インデックス抽出は構文エラーがあるファイルでも壊れていない宣言（`component` / `entity` / `fun` / 変数）を拾って動作させる
  - 未対応のリクエスト（`id` 付き）が来たら無言で無視せず「Method not found」を返してクライアントを待たせない

---

## 3. 制約（絶対に守るルール）
- **Open-Core 境界**: `axiom-common` と `axiom-frontend` のみに依存し、Private Core（IR / JIT / AOT）へは一切依存しない（`ComponentRegistry_DOD` の参照も `AXIOM_HAS_PRIVATE_CORE` 有無に関わらず安全に動くようにする）
- **LSP 座標系と文字数切り出し**: LSP の行・列は 0-based（`TypeChecker` の `SourceLocation` は 1-based）。行 0 / 列 0 でアンダーフローさせない
- **外部ライブラリ追加なし・警告ゼロ**: JSON 解析・LSP フレーム処理は標準 C++ のみで簡潔に書き、全ターゲット `-Wall -Wextra -Wpedantic -Wshadow -Wconversion` で警告ゼロを維持する
- **テスト可能性**: I/O を `std::istream` / `std::ostream` と純粋なデータ構造に分離し、`tests/unit/test_lsp.cpp` から標準入出力を起動せずに高速検証できるようにする
