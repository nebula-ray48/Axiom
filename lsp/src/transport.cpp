/*
 * Copyright (c) 2026 Nebula-Ray42
 *
 * This Source Code Form is subject to the terms of the Mozilla Public License, v. 2.0.
 * If a copy of the MPL was not distributed with this file, You can obtain one at
 * https://mozilla.org/MPL/2.0/.
 */

#include "axiom/lsp/transport.h"

#include <charconv>
#include <cctype>
#include <iostream>

namespace axiom::lsp {

namespace {

constexpr size_t kMaxLspPayloadBytes = 64U * 1024U * 1024U;

[[nodiscard]] bool iequals(std::string_view a, std::string_view b) noexcept {
    if (a.size() != b.size()) {
        return false;
    }
    for (size_t i = 0; i < a.size(); ++i) {
        const auto ca = static_cast<unsigned char>(a[i]);
        const auto cb = static_cast<unsigned char>(b[i]);
        if (std::tolower(ca) != std::tolower(cb)) {
            return false;
        }
    }
    return true;
}

[[nodiscard]] std::string_view trim_ws(std::string_view s) noexcept {
    while (!s.empty() && (s.front() == ' ' || s.front() == '\t' || s.front() == '\r')) {
        s.remove_prefix(1);
    }
    while (!s.empty() && (s.back() == ' ' || s.back() == '\t' || s.back() == '\r')) {
        s.remove_suffix(1);
    }
    return s;
}

}  // namespace

bool read_lsp_message(std::istream& in, std::string& out_body) {
    out_body.clear();
    size_t content_length     = 0;
    bool   has_content_length = false;

    std::string line;
    while (std::getline(in, line)) {
        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }
        if (line.empty()) {
            break;
        }
        const size_t colon = line.find(':');
        if (colon == std::string::npos) {
            continue;
        }
        const std::string_view name  = trim_ws(std::string_view(line).substr(0, colon));
        const std::string_view value = trim_ws(std::string_view(line).substr(colon + 1));
        if (iequals(name, "Content-Length")) {
            size_t parsed = 0;
            auto   res    = std::from_chars(value.data(), value.data() + value.size(), parsed);
            if (res.ec != std::errc{} || res.ptr != value.data() + value.size() || parsed > kMaxLspPayloadBytes) {
                return false;
            }
            content_length     = parsed;
            has_content_length = true;
        }
    }

    if (!has_content_length) {
        return false;
    }

    out_body.resize(content_length);
    if (content_length > 0) {
        in.read(out_body.data(), static_cast<std::streamsize>(content_length));
        if (in.gcount() != static_cast<std::streamsize>(content_length)) {
            out_body.clear();
            return false;
        }
    }
    return true;
}

void write_lsp_message(std::ostream& out, std::string_view body) {
    out << "Content-Length: " << body.size() << "\r\n\r\n";
    out.write(body.data(), static_cast<std::streamsize>(body.size()));
    out.flush();
}

}  // namespace axiom::lsp
