# Axiom Language Support for VSCode

Lightweight VSCode extension (`npm install` 不要) providing:
- Syntax highlighting (`.ax`)
- Real-time syntax & type diagnostics via `axiom-lsp`
- Context-aware ECS (`Component.field`, `forEach`/`spawn` entity names), local/param, and type completion
- Hover type/definition previews

## 使い方

1. まず `axiom-lsp` をビルドします：
   ```bash
   cmake --build --preset default --target axiom-lsp
   ```
   （生成先: `./build/lsp/axiom-lsp`）

2. 以下のどちらかで VSCode に読み込みます：
   - **テスト起動**:
     ```bash
     code --extensionDevelopmentPath=/path/to/nexa/editors/vscode-axiom /path/to/nexa
     ```
   - **常設インストール（シンボリックリンク）**:
     ```bash
     ln -s /path/to/nexa/editors/vscode-axiom ~/.vscode/extensions/axiom-lang
     ```

3. ビルド先が異なる場合は VSCode 設定 `"axiom.lsp.path"` に `axiom-lsp` のフルパスを指定してください。
