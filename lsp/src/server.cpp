/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/lsp/server.h"

#include "axiom/lsp/language_service.h"
#include "axiom/lsp/transport.h"

namespace axiom::lsp {

namespace {

[[nodiscard]] JsonValue range_to_json(const LspRange& r) {
    JsonValue start = JsonValue::make_object();
    start.set("line", JsonValue::make_int(static_cast<int64_t>(r.start.line)));
    start.set("character", JsonValue::make_int(static_cast<int64_t>(r.start.character)));

    JsonValue end = JsonValue::make_object();
    end.set("line", JsonValue::make_int(static_cast<int64_t>(r.end.line)));
    end.set("character", JsonValue::make_int(static_cast<int64_t>(r.end.character)));

    JsonValue obj = JsonValue::make_object();
    obj.set("start", std::move(start));
    obj.set("end", std::move(end));
    return obj;
}

[[nodiscard]] JsonValue make_response(const JsonValue& id, JsonValue result) {
    JsonValue resp = JsonValue::make_object();
    resp.set("jsonrpc", JsonValue::make_string("2.0"));
    resp.set("id", id);
    resp.set("result", std::move(result));
    return resp;
}

[[nodiscard]] JsonValue make_error_response(const JsonValue& id, int64_t code, std::string message) {
    JsonValue err = JsonValue::make_object();
    err.set("code", JsonValue::make_int(code));
    err.set("message", JsonValue::make_string(std::move(message)));

    JsonValue resp = JsonValue::make_object();
    resp.set("jsonrpc", JsonValue::make_string("2.0"));
    resp.set("id", id);
    resp.set("error", std::move(err));
    return resp;
}

[[nodiscard]] bool extract_text_doc_position(const JsonValue* params,
                                             std::string&     out_uri,
                                             uint32_t&        out_line,
                                             uint32_t&        out_char) {
    if (params == nullptr) {
        return false;
    }
    const JsonValue* text_doc = params->find("textDocument");
    const JsonValue* pos      = params->find("position");
    if (text_doc == nullptr || pos == nullptr) {
        return false;
    }
    const JsonValue* uri  = text_doc->find("uri");
    const JsonValue* line = pos->find("line");
    const JsonValue* ch   = pos->find("character");
    if (uri == nullptr || uri->kind != JsonKind::String || line == nullptr || ch == nullptr) {
        return false;
    }
    const int64_t raw_line = line->as_int(-1);
    const int64_t raw_char = ch->as_int(-1);
    if (raw_line < 0 || raw_char < 0) {
        return false;
    }
    out_uri  = uri->str_val;
    out_line = static_cast<uint32_t>(raw_line);
    out_char = static_cast<uint32_t>(raw_char);
    return true;
}

}  // namespace

std::string LspServer::make_diagnostics_notification(const std::string& uri, std::string_view source) const {
    const auto diagnostics = LanguageService::analyze_diagnostics(source);

    JsonValue diag_arr = JsonValue::make_array();
    for (size_t i = 0; i < diagnostics.size(); ++i) {
        JsonValue item = JsonValue::make_object();
        item.set("range", range_to_json(diagnostics[i].range));
        item.set("severity", JsonValue::make_int(static_cast<int64_t>(diagnostics[i].severity)));
        item.set("source", JsonValue::make_string(diagnostics[i].source));
        item.set("message", JsonValue::make_string(diagnostics[i].message));
        diag_arr.push_back(std::move(item));
    }

    JsonValue params = JsonValue::make_object();
    params.set("uri", JsonValue::make_string(uri));
    params.set("diagnostics", std::move(diag_arr));

    JsonValue note = JsonValue::make_object();
    note.set("jsonrpc", JsonValue::make_string("2.0"));
    note.set("method", JsonValue::make_string("textDocument/publishDiagnostics"));
    note.set("params", std::move(params));
    return dump_json(note);
}

std::string LspServer::make_clear_diagnostics_notification(const std::string& uri) const {
    JsonValue params = JsonValue::make_object();
    params.set("uri", JsonValue::make_string(uri));
    params.set("diagnostics", JsonValue::make_array());

    JsonValue note = JsonValue::make_object();
    note.set("jsonrpc", JsonValue::make_string("2.0"));
    note.set("method", JsonValue::make_string("textDocument/publishDiagnostics"));
    note.set("params", std::move(params));
    return dump_json(note);
}

void LspServer::handle_message(std::string_view raw_json, std::vector<std::string>& out_messages) {
    JsonValue msg;
    if (!parse_json(raw_json, msg) || msg.kind != JsonKind::Object) {
        out_messages.push_back(dump_json(make_error_response(JsonValue::make_null(), -32700, "Parse error")));
        return;
    }

    const JsonValue* id_ptr     = msg.find("id");
    const JsonValue* method_ptr = msg.find("method");
    const JsonValue* params_ptr = msg.find("params");
    if (method_ptr == nullptr || method_ptr->kind != JsonKind::String) {
        if (id_ptr != nullptr) {
            out_messages.push_back(dump_json(make_error_response(*id_ptr, -32600, "Invalid Request")));
        }
        return;
    }

    const std::string_view method = method_ptr->as_string();

    if (method == "initialize" && id_ptr != nullptr) {
        JsonValue text_sync = JsonValue::make_object();
        text_sync.set("openClose", JsonValue::make_bool(true));
        text_sync.set("change", JsonValue::make_int(1)); // Full text sync
        text_sync.set("save", JsonValue::make_bool(true));

        JsonValue triggers = JsonValue::make_array();
        triggers.push_back(JsonValue::make_string("."));

        JsonValue completion = JsonValue::make_object();
        completion.set("triggerCharacters", std::move(triggers));

        JsonValue capabilities = JsonValue::make_object();
        capabilities.set("textDocumentSync", std::move(text_sync));
        capabilities.set("completionProvider", std::move(completion));
        capabilities.set("hoverProvider", JsonValue::make_bool(true));

        JsonValue server_info = JsonValue::make_object();
        server_info.set("name", JsonValue::make_string("axiom-lsp"));
        server_info.set("version", JsonValue::make_string("0.1.0"));

        JsonValue result = JsonValue::make_object();
        result.set("capabilities", std::move(capabilities));
        result.set("serverInfo", std::move(server_info));

        out_messages.push_back(dump_json(make_response(*id_ptr, std::move(result))));
        return;
    }

    if (method == "initialized") {
        return;
    }

    if (method == "shutdown" && id_ptr != nullptr) {
        shutdown_requested_ = true;
        out_messages.push_back(dump_json(make_response(*id_ptr, JsonValue::make_null())));
        return;
    }

    if (method == "exit") {
        exit_requested_ = true;
        return;
    }

    if (method == "textDocument/didOpen" && params_ptr != nullptr) {
        const JsonValue* text_doc = params_ptr->find("textDocument");
        if (text_doc != nullptr) {
            const JsonValue* uri  = text_doc->find("uri");
            const JsonValue* text = text_doc->find("text");
            if (uri != nullptr && text != nullptr && uri->kind == JsonKind::String && text->kind == JsonKind::String) {
                documents_[uri->str_val] = text->str_val;
                out_messages.push_back(make_diagnostics_notification(uri->str_val, text->str_val));
            }
        }
        return;
    }

    if (method == "textDocument/didChange" && params_ptr != nullptr) {
        const JsonValue* text_doc = params_ptr->find("textDocument");
        const JsonValue* changes  = params_ptr->find("contentChanges");
        if (text_doc != nullptr && changes != nullptr && changes->kind == JsonKind::Array && !changes->arr_val.empty()) {
            const JsonValue* uri  = text_doc->find("uri");
            const JsonValue* text = changes->arr_val.back().find("text");
            if (uri != nullptr && text != nullptr && uri->kind == JsonKind::String && text->kind == JsonKind::String) {
                documents_[uri->str_val] = text->str_val;
                out_messages.push_back(make_diagnostics_notification(uri->str_val, text->str_val));
            }
        }
        return;
    }

    if (method == "textDocument/didSave" && params_ptr != nullptr) {
        const JsonValue* text_doc = params_ptr->find("textDocument");
        if (text_doc != nullptr) {
            const JsonValue* uri = text_doc->find("uri");
            if (uri != nullptr && uri->kind == JsonKind::String) {
                auto it = documents_.find(uri->str_val);
                if (it != documents_.end()) {
                    out_messages.push_back(make_diagnostics_notification(uri->str_val, it->second));
                }
            }
        }
        return;
    }

    if (method == "textDocument/didClose" && params_ptr != nullptr) {
        const JsonValue* text_doc = params_ptr->find("textDocument");
        if (text_doc != nullptr) {
            const JsonValue* uri = text_doc->find("uri");
            if (uri != nullptr && uri->kind == JsonKind::String) {
                documents_.erase(uri->str_val);
                out_messages.push_back(make_clear_diagnostics_notification(uri->str_val));
            }
        }
        return;
    }

    if (method == "textDocument/completion" && id_ptr != nullptr) {
        std::string uri;
        uint32_t    line0 = 0;
        uint32_t    char0 = 0;
        JsonValue   arr   = JsonValue::make_array();
        if (extract_text_doc_position(params_ptr, uri, line0, char0)) {
            auto doc_it = documents_.find(uri);
            if (doc_it != documents_.end()) {
                const auto items = LanguageService::complete(doc_it->second, line0, char0);
                for (size_t i = 0; i < items.size(); ++i) {
                    JsonValue entry = JsonValue::make_object();
                    entry.set("label", JsonValue::make_string(items[i].label));
                    entry.set("kind", JsonValue::make_int(static_cast<int64_t>(items[i].kind)));
                    if (!items[i].detail.empty()) {
                        entry.set("detail", JsonValue::make_string(items[i].detail));
                    }
                    if (!items[i].sort_text.empty()) {
                        entry.set("sortText", JsonValue::make_string(items[i].sort_text));
                    }
                    arr.push_back(std::move(entry));
                }
            }
        }
        JsonValue list = JsonValue::make_object();
        list.set("isIncomplete", JsonValue::make_bool(false));
        list.set("items", std::move(arr));
        out_messages.push_back(dump_json(make_response(*id_ptr, std::move(list))));
        return;
    }

    if (method == "textDocument/hover" && id_ptr != nullptr) {
        std::string uri;
        uint32_t    line0 = 0;
        uint32_t    char0 = 0;
        if (extract_text_doc_position(params_ptr, uri, line0, char0)) {
            auto doc_it = documents_.find(uri);
            if (doc_it != documents_.end()) {
                if (const auto h = LanguageService::hover(doc_it->second, line0, char0)) {
                    JsonValue contents = JsonValue::make_object();
                    contents.set("kind", JsonValue::make_string("markdown"));
                    contents.set("value", JsonValue::make_string(h->markdown));

                    JsonValue res = JsonValue::make_object();
                    res.set("contents", std::move(contents));
                    res.set("range", range_to_json(h->range));
                    out_messages.push_back(dump_json(make_response(*id_ptr, std::move(res))));
                    return;
                }
            }
        }
        out_messages.push_back(dump_json(make_response(*id_ptr, JsonValue::make_null())));
        return;
    }

    if (id_ptr != nullptr) {
        out_messages.push_back(dump_json(make_error_response(*id_ptr, -32601, "Method not found")));
    }
}

int LspServer::run(std::istream& in, std::ostream& out) {
    std::string              body;
    std::vector<std::string> outgoing;
    while (!exit_requested_ && read_lsp_message(in, body)) {
        outgoing.clear();
        handle_message(body, outgoing);
        for (size_t i = 0; i < outgoing.size(); ++i) {
            write_lsp_message(out, outgoing[i]);
        }
    }
    return exit_code();
}

}  // namespace axiom::lsp
