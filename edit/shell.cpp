#define _CRT_SECURE_NO_WARNINGS

#include "shell.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <ctype.h>
#include <stdlib.h>

static std::string trim_line_cr(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t')) a++;
    size_t b = s.size();
    while (b > a && (s[b - 1] == '\r' || s[b - 1] == '\n' || s[b - 1] == ' ' || s[b - 1] == '\t')) b--;
    return s.substr(a, b - a);
}

bool run_shell_capture(const std::string& cmd, std::vector<std::string>& out_lines, unsigned long& out_exit_code) {
    out_lines.clear();
    out_exit_code = 0;

    SECURITY_ATTRIBUTES sa;
    sa.nLength = sizeof(SECURITY_ATTRIBUTES);
    sa.bInheritHandle = TRUE;
    sa.lpSecurityDescriptor = NULL;

    HANDLE h_read = NULL;
    HANDLE h_write = NULL;
    if (!CreatePipe(&h_read, &h_write, &sa, 0)) {
        return false;
    }
    SetHandleInformation(h_read, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOA si = {};
    si.cb = sizeof(STARTUPINFOA);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = h_write;
    si.hStdError = h_write;
    si.hStdInput = GetStdHandle(STD_INPUT_HANDLE);

    PROCESS_INFORMATION pi = {};
    std::string full_cmd = "cmd.exe /d /s /c \"" + cmd + " 2>&1\"";
    std::vector<char> mutable_cmd(full_cmd.begin(), full_cmd.end());
    mutable_cmd.push_back('\0');

    BOOL ok = CreateProcessA(
        NULL,
        mutable_cmd.data(),
        NULL,
        NULL,
        TRUE,
        CREATE_NO_WINDOW,
        NULL,
        NULL,
        &si,
        &pi
    );

    CloseHandle(h_write);
    if (!ok) {
        CloseHandle(h_read);
        return false;
    }

    std::string raw;
    char buf[4096];
    DWORD bytes_read = 0;
    while (ReadFile(h_read, buf, sizeof(buf), &bytes_read, NULL) && bytes_read > 0) {
        raw.append(buf, bytes_read);
        if (raw.size() > (4u << 20)) {
            raw += "\n... [output truncated at 4 MB] ...\n";
            break;
        }
    }
    CloseHandle(h_read);

    WaitForSingleObject(pi.hProcess, 60000);
    DWORD exit_code = 0;
    GetExitCodeProcess(pi.hProcess, &exit_code);
    out_exit_code = (unsigned long)exit_code;

    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);

    size_t pos = 0;
    while (pos < raw.size()) {
        size_t nl = raw.find('\n', pos);
        std::string ln;
        if (nl == std::string::npos) {
            ln = raw.substr(pos);
            pos = raw.size();
        } else {
            ln = raw.substr(pos, nl - pos);
            pos = nl + 1;
        }
        if (!ln.empty() && ln.back() == '\r') ln.pop_back();
        out_lines.push_back(ln);
    }

    return true;
}

static bool has_matching_file(const char* pattern) {
    WIN32_FIND_DATAA ffd;
    HANDLE h = FindFirstFileA(pattern, &ffd);
    if (h == INVALID_HANDLE_VALUE) return false;
    FindClose(h);
    return true;
}

std::string detect_default_makeprg() {
    static std::string s_cached_msbuild;

    if (has_matching_file("*.sln") || has_matching_file("*.vcxproj")) {
        if (s_cached_msbuild.empty()) {
            const char* pfx86 = getenv("ProgramFiles(x86)");
            std::string vswhere = std::string(pfx86 ? pfx86 : "C:\\Program Files (x86)") +
                                  "\\Microsoft Visual Studio\\Installer\\vswhere.exe";
            if (GetFileAttributesA(vswhere.c_str()) != INVALID_FILE_ATTRIBUTES) {
                std::vector<std::string> lines;
                unsigned long code = 0;
                std::string q = "\"" + vswhere + "\" -latest -requires Microsoft.Component.MSBuild -find MSBuild\\**\\Bin\\MSBuild.exe";
                if (run_shell_capture(q, lines, code) && code == 0 && !lines.empty()) {
                    std::string candidate = trim_line_cr(lines[0]);
                    if (!candidate.empty() && GetFileAttributesA(candidate.c_str()) != INVALID_FILE_ATTRIBUTES) {
                        s_cached_msbuild = "\"" + candidate + "\"";
                    }
                }
            }
            if (s_cached_msbuild.empty()) {
                s_cached_msbuild = "msbuild";
            }
        }
        return s_cached_msbuild + " /v:minimal /nologo";
    }

    if (has_matching_file("CMakeLists.txt")) {
        return "cmake --build build";
    }
    if (has_matching_file("Makefile") || has_matching_file("makefile")) {
        return "make";
    }
    return "msbuild /v:minimal /nologo";
}

bool parse_diagnostic_line(const std::string& line, quickfix_item_t& out_item) {
    std::string trimmed = trim_line_cr(line);
    if (trimmed.size() < 5) return false;

    // 1. MSVC pattern: `filepath(line,col): ...` or `filepath(line): ...`
    size_t open_p = trimmed.find('(');
    size_t close_p = (open_p != std::string::npos) ? trimmed.find(')', open_p + 1) : std::string::npos;
    if (open_p != std::string::npos && open_p > 0 && close_p != std::string::npos &&
        close_p + 1 < trimmed.size() && trimmed[close_p + 1] == ':') {
        std::string fname = trim_line_cr(trimmed.substr(0, open_p));
        std::string nums = trimmed.substr(open_p + 1, close_p - open_p - 1);
        size_t comma = nums.find(',');
        std::string l_str = (comma == std::string::npos) ? nums : nums.substr(0, comma);
        std::string c_str = (comma == std::string::npos) ? "1" : nums.substr(comma + 1);

        bool l_ok = !l_str.empty();
        for (size_t i = 0; i < l_str.size(); i++) {
            if (!isdigit((unsigned char)l_str[i])) l_ok = false;
        }
        if (l_ok && !fname.empty()) {
            out_item.filename = fname;
            out_item.line = atoi(l_str.c_str());
            out_item.col = atoi(c_str.c_str());
            if (out_item.col < 1) out_item.col = 1;
            out_item.message = trim_line_cr(trimmed.substr(close_p + 2));
            return out_item.line >= 1;
        }
    }

    // 2. GCC / Clang / Rust pattern: `filepath:line:col: message` (skip Windows drive letter `C:`)
    size_t search_start = (trimmed.size() > 2 && isalpha((unsigned char)trimmed[0]) && trimmed[1] == ':') ? 2 : 0;
    size_t c1 = trimmed.find(':', search_start);
    if (c1 != std::string::npos && c1 > 0 && c1 + 1 < trimmed.size() && isdigit((unsigned char)trimmed[c1 + 1])) {
        size_t p = c1 + 1;
        while (p < trimmed.size() && isdigit((unsigned char)trimmed[p])) p++;
        int ln_num = atoi(trimmed.substr(c1 + 1, p - (c1 + 1)).c_str());
        int col_num = 1;
        size_t msg_start = p;

        if (p < trimmed.size() && trimmed[p] == ':' && p + 1 < trimmed.size() && isdigit((unsigned char)trimmed[p + 1])) {
            size_t p2 = p + 1;
            while (p2 < trimmed.size() && isdigit((unsigned char)trimmed[p2])) p2++;
            col_num = atoi(trimmed.substr(p + 1, p2 - (p + 1)).c_str());
            msg_start = p2;
        }
        if (msg_start < trimmed.size() && trimmed[msg_start] == ':') msg_start++;

        std::string fname = trim_line_cr(trimmed.substr(0, c1));
        if (!fname.empty() && ln_num >= 1) {
            out_item.filename = fname;
            out_item.line = ln_num;
            out_item.col = (col_num >= 1) ? col_num : 1;
            out_item.message = trim_line_cr(trimmed.substr(msg_start));
            return true;
        }
    }

    return false;
}

void extract_quickfix_list(const std::vector<std::string>& lines, std::vector<quickfix_item_t>& out_items) {
    out_items.clear();
    for (size_t i = 0; i < lines.size(); i++) {
        quickfix_item_t item;
        if (parse_diagnostic_line(lines[i], item)) {
            out_items.push_back(item);
        }
    }
}

