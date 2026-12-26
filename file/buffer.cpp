#define _CRT_SECURE_NO_WARNINGS

#include "buffer.hpp"
#include "rle.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <fstream>
#include <sstream>

uint64_t query_file_mtime(const std::string& filename) {
    if (filename.empty()) return 0;

    WIN32_FILE_ATTRIBUTE_DATA fad;
    if (!GetFileAttributesExA(filename.c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    if (fad.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
        return 0;
    }

    ULARGE_INTEGER uli;
    uli.LowPart = fad.ftLastWriteTime.dwLowDateTime;
    uli.HighPart = fad.ftLastWriteTime.dwHighDateTime;
    return (uint64_t)uli.QuadPart;
}

bool is_buffer_externally_modified(const file_buffer_t& buffer) {
    if (buffer.name.empty() || buffer.newfile || buffer.disk_mtime == 0) {
        return false;
    }
    uint64_t cur_mtime = query_file_mtime(buffer.name);
    if (cur_mtime == 0) {
        return false;
    }
    return cur_mtime != buffer.disk_mtime;
}

file_buffer_t create_empty_buffer() {
    file_buffer_t buffer;
    buffer.name = "";
    buffer.lines.push_back("");
    buffer.modified = false;
    buffer.newfile = true;
    buffer.has_trailing_newline = true;
    buffer.eol = EOL_CRLF;
    buffer.encoding = NONE;
    buffer.disk_mtime = 0;
    return buffer;
}

file_buffer_t load_file(const std::string& filename, encoding_flag_t eflag) {
    if (filename.empty()) {
        return create_empty_buffer();
    }

    file_buffer_t buffer;
    buffer.name = filename;
    buffer.modified = false;
    buffer.newfile = false;
    buffer.has_trailing_newline = true;
    buffer.eol = EOL_CRLF;
    buffer.encoding = eflag;
    buffer.disk_mtime = query_file_mtime(filename);

    std::ifstream file(filename, std::ios::binary);
    if (!file.is_open()) {
        buffer.lines.push_back("");
        buffer.newfile = true;
        buffer.disk_mtime = 0;
        return buffer;
    }

    std::ostringstream ss;
    ss << file.rdbuf();
    std::string content = ss.str();
    file.close();

    // Strip optional UTF-8 BOM if present at start of file
    if (content.size() >= 3 &&
        (unsigned char)content[0] == 0xEF &&
        (unsigned char)content[1] == 0xBB &&
        (unsigned char)content[2] == 0xBF) {
        content.erase(0, 3);
    }

    if (content.empty()) {
        buffer.lines.push_back("");
        buffer.has_trailing_newline = false;
        return buffer;
    }

    size_t first_nl = content.find('\n');
    if (first_nl != std::string::npos) {
        if (first_nl > 0 && content[first_nl - 1] == '\r') {
            buffer.eol = EOL_CRLF;
        } else {
            buffer.eol = EOL_LF;
        }
    } else {
        buffer.eol = EOL_LF;
    }

    buffer.has_trailing_newline = (content.back() == '\n');

    size_t pos = 0;
    size_t len = content.size();
    while (pos < len) {
        size_t nl = content.find('\n', pos);
        std::string line;
        if (nl == std::string::npos) {
            line = content.substr(pos);
            pos = len;
        } else {
            line = content.substr(pos, nl - pos);
            pos = nl + 1;
        }

        if (!line.empty() && line.back() == '\r') {
            line.pop_back();
        }

        if (eflag == RLE) {
            std::string decoded;
            rle_decode(line, decoded);
            line = decoded;
        }

        buffer.lines.push_back(line);
    }

    if (buffer.lines.empty()) {
        buffer.lines.push_back("");
    }

    return buffer;
}

int save_file(file_buffer_t& buffer, encoding_flag_t eflag) {
    if (buffer.name.empty()) {
        return -2;
    }

    std::ofstream fp(buffer.name, std::ios::binary | std::ios::trunc);
    if (!fp.is_open()) {
        return -1;
    }

    const char* eol_str = (buffer.eol == EOL_CRLF) ? "\r\n" : "\n";

    for (size_t i = 0; i < buffer.lines.size(); i++) {
        if (eflag == RLE) {
            std::string encoded;
            rle_encode(buffer.lines[i], encoded);
            fp.write(encoded.data(), (std::streamsize)encoded.size());
        } else {
            fp.write(buffer.lines[i].data(), (std::streamsize)buffer.lines[i].size());
        }

        if (i + 1 < buffer.lines.size()) {
            fp << eol_str;
        } else if (buffer.has_trailing_newline && !(buffer.lines.size() == 1 && buffer.lines[0].empty())) {
            fp << eol_str;
        }
    }

    if (!fp.good()) {
        return -1;
    }

    fp.close();
    buffer.modified = false;
    buffer.newfile = false;
    buffer.encoding = eflag;
    buffer.disk_mtime = query_file_mtime(buffer.name);
    return 0;
}