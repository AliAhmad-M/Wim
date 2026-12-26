#pragma once

#include <string>
#include <vector>

typedef struct {
    std::string filename;
    int line;
    int col;
    std::string message;
} quickfix_item_t;

// Execute a shell command synchronously via Win32 pipe and capture stdout + stderr lines
bool run_shell_capture(const std::string& cmd, std::vector<std::string>& out_lines, unsigned long& out_exit_code);

// Auto-detect build command for current workspace (MSBuild via vswhere for .sln/.vcxproj, cmake, or make)
std::string detect_default_makeprg();

// Parse a single compiler output line (MSVC `file(line,col): ...` or GCC/Clang `file:line:col: ...`)
bool parse_diagnostic_line(const std::string& line, quickfix_item_t& out_item);

// Extract all compiler diagnostics from captured build output lines
void extract_quickfix_list(const std::vector<std::string>& lines, std::vector<quickfix_item_t>& out_items);

