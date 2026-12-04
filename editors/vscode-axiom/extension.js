'use strict';

const fs = require('fs');
const path = require('path');
const { spawn } = require('child_process');
const vscode = require('vscode');

const LSP_KIND_MAP = {
  1: vscode.CompletionItemKind.Text,
  2: vscode.CompletionItemKind.Method,
  3: vscode.CompletionItemKind.Function,
  5: vscode.CompletionItemKind.Field,
  6: vscode.CompletionItemKind.Variable,
  14: vscode.CompletionItemKind.Keyword,
  22: vscode.CompletionItemKind.Struct,
  25: vscode.CompletionItemKind.TypeParameter,
};

function resolveLspExecutable(output) {
  const config = vscode.workspace.getConfiguration('axiom');
  const configured = (config.get('lsp.path') || '').trim();
  if (configured.length > 0 && fs.existsSync(configured)) {
    return configured;
  }

  const exeName = process.platform === 'win32' ? 'axiom-lsp.exe' : 'axiom-lsp';
  const folders = vscode.workspace.workspaceFolders || [];
  for (const folder of folders) {
    const candidates = [
      path.join(folder.uri.fsPath, 'build', 'lsp', exeName),
      path.join(folder.uri.fsPath, 'cmake-build-debug', 'lsp', exeName),
      path.join(folder.uri.fsPath, 'cmake-build', 'lsp', exeName),
    ];
    for (const candidate of candidates) {
      if (fs.existsSync(candidate)) {
        return candidate;
      }
    }
  }

  output.appendLine('axiom-lsp not found in workspace build directories; falling back to PATH ("' + exeName + '").');
  return exeName;
}

function lspRangeToVscode(r) {
  return new vscode.Range(
    new vscode.Position(r.start.line, r.start.character),
    new vscode.Position(r.end.line, r.end.character)
  );
}

class StdioLspClient {
  constructor(executable, output, diagnostics) {
    this.executable = executable;
    this.output = output;
    this.diagnostics = diagnostics;
    this.proc = null;
    this.nextId = 1;
    this.pending = new Map();
    this.recvBuffer = Buffer.alloc(0);
    this.ready = false;
  }

  start() {
    this.proc = spawn(this.executable, [], { stdio: ['pipe', 'pipe', 'pipe'] });

    this.proc.on('error', (err) => {
      this.output.appendLine(`[error] failed to start ${this.executable}: ${err.message}`);
      this.failAllPending(err);
    });

    this.proc.on('exit', (code, signal) => {
      this.output.appendLine(`[info] axiom-lsp exited (code=${code}, signal=${signal})`);
      this.ready = false;
      this.failAllPending(new Error('axiom-lsp exited'));
    });

    this.proc.stderr.on('data', (chunk) => {
      this.output.appendLine(`[stderr] ${chunk.toString('utf8').trimEnd()}`);
    });

    this.proc.stdout.on('data', (chunk) => {
      this.recvBuffer = Buffer.concat([this.recvBuffer, chunk]);
      this.drainMessages();
    });

    return this.sendRequest('initialize', {
      processId: process.pid,
      rootUri: null,
      capabilities: {},
    }).then(() => {
      this.ready = true;
      this.sendNotification('initialized', {});
    });
  }

  failAllPending(err) {
    for (const entry of this.pending.values()) {
      clearTimeout(entry.timer);
      entry.reject(err);
    }
    this.pending.clear();
  }

  drainMessages() {
    while (true) {
      const headerEnd = this.recvBuffer.indexOf('\r\n\r\n');
      if (headerEnd === -1) {
        return;
      }
      const headerStr = this.recvBuffer.slice(0, headerEnd).toString('ascii');
      const match = /content-length:\s*(\d+)/i.exec(headerStr);
      if (!match) {
        this.recvBuffer = this.recvBuffer.slice(headerEnd + 4);
        continue;
      }
      const length = parseInt(match[1], 10);
      const bodyStart = headerEnd + 4;
      if (this.recvBuffer.length < bodyStart + length) {
        return;
      }
      const jsonStr = this.recvBuffer.slice(bodyStart, bodyStart + length).toString('utf8');
      this.recvBuffer = this.recvBuffer.slice(bodyStart + length);

      try {
        this.handleIncoming(JSON.parse(jsonStr));
      } catch (e) {
        this.output.appendLine(`[error] invalid JSON from server: ${e.message}`);
      }
    }
  }

  handleIncoming(msg) {
    if (Object.prototype.hasOwnProperty.call(msg, 'id') && this.pending.has(msg.id)) {
      const entry = this.pending.get(msg.id);
      this.pending.delete(msg.id);
      clearTimeout(entry.timer);
      if (msg.error) {
        entry.reject(new Error(msg.error.message || 'LSP error'));
      } else {
        entry.resolve(msg.result);
      }
      return;
    }

    if (msg.method === 'textDocument/publishDiagnostics' && msg.params) {
      const uri = vscode.Uri.parse(msg.params.uri);
      const list = (msg.params.diagnostics || []).map((d) => {
        const diag = new vscode.Diagnostic(
          lspRangeToVscode(d.range),
          d.message || 'Unknown error',
          vscode.DiagnosticSeverity.Error
        );
        diag.source = d.source || 'axiom';
        return diag;
      });
      this.diagnostics.set(uri, list);
    }
  }

  sendRaw(payloadObj) {
    if (!this.proc || !this.proc.stdin || !this.proc.stdin.writable) {
      return;
    }
    const json = JSON.stringify(payloadObj);
    const bytes = Buffer.byteLength(json, 'utf8');
    const frame = `Content-Length: ${bytes}\r\n\r\n${json}`;
    this.proc.stdin.write(frame, 'utf8');
  }

  sendNotification(method, params) {
    this.sendRaw({ jsonrpc: '2.0', method, params });
  }

  sendRequest(method, params) {
    const id = this.nextId++;
    return new Promise((resolve, reject) => {
      const timer = setTimeout(() => {
        if (this.pending.has(id)) {
          this.pending.delete(id);
          reject(new Error(`LSP request timeout: ${method}`));
        }
      }, 3000);
      this.pending.set(id, { resolve, reject, timer });
      this.sendRaw({ jsonrpc: '2.0', id, method, params });
    });
  }

  async stop() {
    if (!this.proc) {
      return;
    }
    try {
      if (this.ready) {
        await this.sendRequest('shutdown', null);
        this.sendNotification('exit', null);
      }
    } catch (_) {
      // Ignore shutdown errors during extension deactivation
    }
    if (this.proc && !this.proc.killed) {
      this.proc.kill();
    }
    this.proc = null;
  }
}

let activeClient = null;
let watchedExecutable = null;
let watchDebounceTimer = null;
let lifecycleQueue = Promise.resolve();

function clearBinaryWatch() {
  if (watchDebounceTimer) {
    clearTimeout(watchDebounceTimer);
    watchDebounceTimer = null;
  }
  if (watchedExecutable) {
    fs.unwatchFile(watchedExecutable);
    watchedExecutable = null;
  }
}

async function activate(context) {
  const output = vscode.window.createOutputChannel('Axiom LSP');
  const diagnostics = vscode.languages.createDiagnosticCollection('axiom');
  context.subscriptions.push(output, diagnostics);

  const syncOpenDoc = (doc) => {
    if (doc.languageId !== 'axiom' || !activeClient || !activeClient.ready) {
      return;
    }
    activeClient.sendNotification('textDocument/didOpen', {
      textDocument: {
        uri: doc.uri.toString(),
        languageId: 'axiom',
        version: doc.version,
        text: doc.getText(),
      },
    });
  };

  const startClient = async (reason) => {
    diagnostics.clear();
    if (activeClient) {
      await activeClient.stop();
      activeClient = null;
    }

    const exe = resolveLspExecutable(output);
    output.appendLine(`[info] starting axiom-lsp (${reason}): ${exe}`);

    if (path.isAbsolute(exe) && watchedExecutable !== exe) {
      clearBinaryWatch();
      watchedExecutable = exe;
      fs.watchFile(exe, { persistent: false, interval: 1500 }, (curr, prev) => {
        if (curr.mtimeMs !== prev.mtimeMs && curr.size > 0) {
          if (watchDebounceTimer) {
            clearTimeout(watchDebounceTimer);
          }
          watchDebounceTimer = setTimeout(() => {
            watchDebounceTimer = null;
            restartClient('executable updated');
          }, 300);
        }
      });
    }

    const client = new StdioLspClient(exe, output, diagnostics);
    activeClient = client;
    try {
      await client.start();
      for (const doc of vscode.workspace.textDocuments) {
        syncOpenDoc(doc);
      }
    } catch (err) {
      output.appendLine(`[warn] Axiom LSP failed to initialize: ${err.message}`);
    }
  };

  const restartClient = (reason) => {
    lifecycleQueue = lifecycleQueue.then(() => startClient(reason));
    return lifecycleQueue;
  };

  await restartClient('initial activation');

  context.subscriptions.push(
    vscode.commands.registerCommand('axiom.restartServer', () =>
      restartClient('manual restart')
    ),

    vscode.workspace.onDidOpenTextDocument(syncOpenDoc),

    vscode.workspace.onDidChangeTextDocument((e) => {
      if (e.document.languageId !== 'axiom' || !activeClient || !activeClient.ready) {
        return;
      }
      activeClient.sendNotification('textDocument/didChange', {
        textDocument: {
          uri: e.document.uri.toString(),
          version: e.document.version,
        },
        contentChanges: [{ text: e.document.getText() }],
      });
    }),

    vscode.workspace.onDidSaveTextDocument((doc) => {
      if (doc.languageId !== 'axiom' || !activeClient || !activeClient.ready) {
        return;
      }
      activeClient.sendNotification('textDocument/didSave', {
        textDocument: { uri: doc.uri.toString() },
      });
    }),

    vscode.workspace.onDidCloseTextDocument((doc) => {
      if (doc.languageId !== 'axiom' || !activeClient || !activeClient.ready) {
        return;
      }
      diagnostics.delete(doc.uri);
      activeClient.sendNotification('textDocument/didClose', {
        textDocument: { uri: doc.uri.toString() },
      });
    }),

    vscode.languages.registerCompletionItemProvider(
      'axiom',
      {
        async provideCompletionItems(doc, position) {
          if (!activeClient || !activeClient.ready) {
            return [];
          }
          try {
            const res = await activeClient.sendRequest('textDocument/completion', {
              textDocument: { uri: doc.uri.toString() },
              position: { line: position.line, character: position.character },
            });
            const items = (res && res.items) || [];
            return items.map((item) => {
              const ci = new vscode.CompletionItem(
                item.label,
                LSP_KIND_MAP[item.kind] || vscode.CompletionItemKind.Text
              );
              if (item.detail) {
                ci.detail = item.detail;
              }
              if (item.sortText) {
                ci.sortText = item.sortText;
              }
              return ci;
            });
          } catch (_) {
            return [];
          }
        },
      },
      '.'
    ),

    vscode.languages.registerHoverProvider('axiom', {
      async provideHover(doc, position) {
        if (!activeClient || !activeClient.ready) {
          return null;
        }
        try {
          const res = await activeClient.sendRequest('textDocument/hover', {
            textDocument: { uri: doc.uri.toString() },
            position: { line: position.line, character: position.character },
          });
          if (!res || !res.contents) {
            return null;
          }
          const md = new vscode.MarkdownString(res.contents.value || '');
          const range = res.range ? lspRangeToVscode(res.range) : undefined;
          return new vscode.Hover(md, range);
        } catch (_) {
          return null;
        }
      },
    })
  );
}

async function deactivate() {
  clearBinaryWatch();
  if (activeClient) {
    await activeClient.stop();
    activeClient = null;
  }
}

module.exports = { activate, deactivate };
