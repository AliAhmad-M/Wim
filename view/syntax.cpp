#include "syntax.hpp"
#include "../common/color.hpp"

#include <algorithm>
#include <ctype.h>

static std::string to_lower_ascii(const std::string& s) {
    std::string out = s;
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = (char)tolower((unsigned char)out[i]);
    }
    return out;
}

filetype_t detect_filetype(const std::string& filename) {
    if (filename.empty()) {
        return FT_PLAIN;
    }

    // Extract basename
    size_t slash = filename.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? filename : filename.substr(slash + 1);
    std::string lower_base = to_lower_ascii(base);

    if (lower_base == ".wimrc" || lower_base == "makefile" || lower_base == "cmakelists.txt") {
        return FT_SCRIPT;
    }

    size_t dot = lower_base.find_last_of('.');
    if (dot == std::string::npos) {
        return FT_PLAIN;
    }

    std::string ext = lower_base.substr(dot);
    if (ext == ".c" || ext == ".cpp" || ext == ".cc" || ext == ".cxx" ||
        ext == ".h" || ext == ".hpp" || ext == ".hh" || ext == ".hxx" ||
        ext == ".inl" || ext == ".cs" || ext == ".java" || ext == ".js" ||
        ext == ".ts" || ext == ".rs" || ext == ".go" || ext == ".glsl" || ext == ".hlsl") {
        return FT_CPP;
    }
    if (ext == ".py" || ext == ".pyw") {
        return FT_PYTHON;
    }
    if (ext == ".json" || ext == ".jsonc") {
        return FT_JSON;
    }
    if (ext == ".md" || ext == ".markdown") {
        return FT_MARKDOWN;
    }
    if (ext == ".ps1" || ext == ".sh" || ext == ".bash" || ext == ".zsh" ||
        ext == ".toml" || ext == ".ini" || ext == ".cfg" || ext == ".yaml" || ext == ".yml") {
        return FT_SCRIPT;
    }

    return FT_PLAIN;
}

const char* filetype_name(filetype_t ft) {
    switch (ft) {
    case FT_CPP:      return "C/C++";
    case FT_PYTHON:   return "Python";
    case FT_JSON:     return "JSON";
    case FT_MARKDOWN: return "Markdown";
    case FT_SCRIPT:   return "Script";
    case FT_EXPLORER: return "Explorer";
    case FT_COMPILER: return "Output";
    default:          return "Text";
    }
}

const char* token_ansi_color(uint8_t tok) {
    switch ((token_type_t)tok) {
    case TOK_KEYWORD:  return BBLU;
    case TOK_TYPE:     return BCYN;
    case TOK_CONTROL:  return BMAG;
    case TOK_PREPROC:  return MAG;
    case TOK_STRING:   return YEL;
    case TOK_CHAR:     return BYEL;
    case TOK_COMMENT:  return GRN;
    case TOK_NUMBER:   return CYN;
    case TOK_FUNCTION: return BYEL;
    case TOK_HEADING:  return BCYN CBOLD;
    case TOK_OPERATOR: return WHT;
    default:           return WHT;
    }
}

static bool is_word_in_list(const std::string& word, const char* const* list, size_t count) {
    for (size_t i = 0; i < count; i++) {
        if (word == list[i]) return true;
    }
    return false;
}

static uint8_t advance_line_state(const std::string& line, filetype_t ft, uint8_t state) {
    size_t n = line.size();
    size_t i = 0;

    if (ft == FT_CPP || ft == FT_JSON) {
        while (i < n) {
            if (state == ML_BLOCK_COMMENT) {
                if (i + 1 < n && line[i] == '*' && line[i + 1] == '/') {
                    state = ML_NORMAL;
                    i += 2;
                } else {
                    i++;
                }
            } else {
                if (i + 1 < n && line[i] == '/' && line[i + 1] == '/') {
                    break;
                }
                if (i + 1 < n && line[i] == '/' && line[i + 1] == '*') {
                    state = ML_BLOCK_COMMENT;
                    i += 2;
                    continue;
                }
                if (line[i] == '"' || line[i] == '\'') {
                    char q = line[i++];
                    while (i < n) {
                        if (line[i] == '\\' && i + 1 < n) {
                            i += 2;
                        } else if (line[i] == q) {
                            i++;
                            break;
                        } else {
                            i++;
                        }
                    }
                    continue;
                }
                i++;
            }
        }
    } else if (ft == FT_PYTHON) {
        while (i < n) {
            if (state == ML_TRIPLE_DQ) {
                if (i + 2 < n && line[i] == '"' && line[i + 1] == '"' && line[i + 2] == '"') {
                    state = ML_NORMAL;
                    i += 3;
                } else {
                    i++;
                }
            } else if (state == ML_TRIPLE_SQ) {
                if (i + 2 < n && line[i] == '\'' && line[i + 1] == '\'' && line[i + 2] == '\'') {
                    state = ML_NORMAL;
                    i += 3;
                } else {
                    i++;
                }
            } else {
                if (line[i] == '#') break;
                if (i + 2 < n && line[i] == '"' && line[i + 1] == '"' && line[i + 2] == '"') {
                    state = ML_TRIPLE_DQ;
                    i += 3;
                    continue;
                }
                if (i + 2 < n && line[i] == '\'' && line[i + 1] == '\'' && line[i + 2] == '\'') {
                    state = ML_TRIPLE_SQ;
                    i += 3;
                    continue;
                }
                if (line[i] == '"' || line[i] == '\'') {
                    char q = line[i++];
                    while (i < n) {
                        if (line[i] == '\\' && i + 1 < n) i += 2;
                        else if (line[i] == q) { i++; break; }
                        else i++;
                    }
                    continue;
                }
                i++;
            }
        }
    } else if (ft == FT_MARKDOWN) {
        size_t first = 0;
        while (first < n && (line[first] == ' ' || line[first] == '\t')) first++;
        if (first + 2 < n && line[first] == '`' && line[first + 1] == '`' && line[first + 2] == '`') {
            state = (state == ML_CODE_FENCE) ? ML_NORMAL : ML_CODE_FENCE;
        }
    }

    return state;
}

void compute_line_states(const std::vector<std::string>& lines, filetype_t ft, std::vector<uint8_t>& out_states) {
    out_states.resize(lines.size(), ML_NORMAL);
    if (ft == FT_PLAIN || lines.empty()) {
        return;
    }

    uint8_t state = ML_NORMAL;
    for (size_t i = 0; i < lines.size(); i++) {
        out_states[i] = state;
        state = advance_line_state(lines[i], ft, state);
    }
}

static void tokenize_cpp_line(const std::string& line, uint8_t state, std::vector<uint8_t>& tok) {
    static const char* const kw_control[] = {
        "break", "case", "catch", "continue", "default", "do", "else",
        "for", "goto", "if", "return", "switch", "throw", "try", "while"
    };
    static const char* const kw_types[] = {
        "auto", "bool", "char", "char16_t", "char32_t", "double", "float",
        "int", "int8_t", "int16_t", "int32_t", "int64_t", "long", "short",
        "signed", "size_t", "ssize_t", "string", "uint8_t", "uint16_t",
        "uint32_t", "uint64_t", "unsigned", "void", "wchar_t",
        "DWORD", "HANDLE", "SHORT", "COORD", "BOOL", "BYTE", "WORD", "SIZE_T"
    };
    static const char* const kw_other[] = {
        "alignas", "alignof", "class", "const", "constexpr", "const_cast",
        "decltype", "delete", "dynamic_cast", "enum", "explicit", "extern",
        "false", "final", "friend", "inline", "mutable", "namespace", "new",
        "noexcept", "nullptr", "NULL", "operator", "override", "private",
        "protected", "public", "register", "reinterpret_cast", "sizeof",
        "static", "static_assert", "static_cast", "struct", "template",
        "this", "thread_local", "true", "typedef", "typeid", "typename",
        "union", "using", "virtual", "volatile", "std", "fn", "let", "mut",
        "pub", "impl", "func", "package", "import", "var", "interface"
    };

    size_t n = line.size();
    size_t i = 0;

    // Preprocessor directive when not inside block comment
    if (state == ML_NORMAL) {
        size_t first = 0;
        while (first < n && (line[first] == ' ' || line[first] == '\t')) first++;
        if (first < n && line[first] == '#') {
            size_t dir_end = first + 1;
            while (dir_end < n && (line[dir_end] == ' ' || line[dir_end] == '\t')) dir_end++;
            while (dir_end < n && isalpha((unsigned char)line[dir_end])) dir_end++;
            for (size_t k = first; k < dir_end; k++) tok[k] = TOK_PREPROC;

            std::string directive = line.substr(first, dir_end - first);
            i = dir_end;
            if (directive.find("include") != std::string::npos) {
                while (i < n && (line[i] == ' ' || line[i] == '\t')) i++;
                if (i < n && line[i] == '<') {
                    size_t close = line.find('>', i + 1);
                    size_t end = (close == std::string::npos) ? n : (close + 1);
                    for (size_t k = i; k < end; k++) tok[k] = TOK_STRING;
                    i = end;
                }
            }
        }
    }

    while (i < n) {
        if (state == ML_BLOCK_COMMENT) {
            if (i + 1 < n && line[i] == '*' && line[i + 1] == '/') {
                tok[i] = TOK_COMMENT;
                tok[i + 1] = TOK_COMMENT;
                state = ML_NORMAL;
                i += 2;
            } else {
                tok[i++] = TOK_COMMENT;
            }
            continue;
        }

        // Single-line comment
        if (i + 1 < n && line[i] == '/' && line[i + 1] == '/') {
            for (size_t k = i; k < n; k++) tok[k] = TOK_COMMENT;
            return;
        }

        // Block comment start
        if (i + 1 < n && line[i] == '/' && line[i + 1] == '*') {
            tok[i] = TOK_COMMENT;
            tok[i + 1] = TOK_COMMENT;
            state = ML_BLOCK_COMMENT;
            i += 2;
            continue;
        }

        // String literal
        if (line[i] == '"') {
            tok[i++] = TOK_STRING;
            while (i < n) {
                tok[i] = TOK_STRING;
                if (line[i] == '\\' && i + 1 < n) {
                    tok[++i] = TOK_STRING;
                } else if (line[i] == '"') {
                    i++;
                    break;
                }
                i++;
            }
            continue;
        }

        // Char literal
        if (line[i] == '\'') {
            tok[i++] = TOK_CHAR;
            while (i < n) {
                tok[i] = TOK_CHAR;
                if (line[i] == '\\' && i + 1 < n) {
                    tok[++i] = TOK_CHAR;
                } else if (line[i] == '\'') {
                    i++;
                    break;
                }
                i++;
            }
            continue;
        }

        // Numeric literal
        if (isdigit((unsigned char)line[i]) ||
            (line[i] == '.' && i + 1 < n && isdigit((unsigned char)line[i + 1]))) {
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '.' || line[i] == '\'')) {
                tok[i++] = TOK_NUMBER;
            }
            continue;
        }

        // Identifier or keyword
        if (isalpha((unsigned char)line[i]) || line[i] == '_') {
            size_t start = i;
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '_')) i++;
            std::string word = line.substr(start, i - start);

            uint8_t kind = TOK_DEFAULT;
            if (is_word_in_list(word, kw_control, sizeof(kw_control) / sizeof(kw_control[0]))) {
                kind = TOK_CONTROL;
            } else if (is_word_in_list(word, kw_types, sizeof(kw_types) / sizeof(kw_types[0]))) {
                kind = TOK_TYPE;
            } else if (is_word_in_list(word, kw_other, sizeof(kw_other) / sizeof(kw_other[0]))) {
                kind = TOK_KEYWORD;
            } else if (word.size() > 2 && word.substr(word.size() - 2) == "_t") {
                kind = TOK_TYPE;
            } else {
                size_t look = i;
                while (look < n && (line[look] == ' ' || line[look] == '\t')) look++;
                if (look < n && line[look] == '(') {
                    kind = TOK_FUNCTION;
                }
            }

            for (size_t k = start; k < i; k++) tok[k] = kind;
            continue;
        }

        i++;
    }
}

static void tokenize_python_line(const std::string& line, uint8_t state, std::vector<uint8_t>& tok) {
    static const char* const py_control[] = {
        "if", "elif", "else", "for", "while", "break", "continue", "return",
        "yield", "try", "except", "finally", "raise", "with", "as", "pass", "match", "case"
    };
    static const char* const py_kw[] = {
        "def", "class", "import", "from", "lambda", "and", "or", "not", "in",
        "is", "None", "True", "False", "global", "nonlocal", "async", "await", "del", "assert", "self"
    };
    static const char* const py_types[] = {
        "int", "float", "str", "bool", "list", "dict", "set", "tuple", "bytes", "object"
    };

    size_t n = line.size();
    size_t i = 0;

    while (i < n) {
        if (state == ML_TRIPLE_DQ) {
            if (i + 2 < n && line[i] == '"' && line[i + 1] == '"' && line[i + 2] == '"') {
                tok[i] = tok[i + 1] = tok[i + 2] = TOK_STRING;
                state = ML_NORMAL;
                i += 3;
            } else {
                tok[i++] = TOK_STRING;
            }
            continue;
        }
        if (state == ML_TRIPLE_SQ) {
            if (i + 2 < n && line[i] == '\'' && line[i + 1] == '\'' && line[i + 2] == '\'') {
                tok[i] = tok[i + 1] = tok[i + 2] = TOK_STRING;
                state = ML_NORMAL;
                i += 3;
            } else {
                tok[i++] = TOK_STRING;
            }
            continue;
        }

        if (line[i] == '#') {
            for (size_t k = i; k < n; k++) tok[k] = TOK_COMMENT;
            return;
        }

        if (line[i] == '@') {
            size_t start = i++;
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '_' || line[i] == '.')) i++;
            for (size_t k = start; k < i; k++) tok[k] = TOK_PREPROC;
            continue;
        }

        if (i + 2 < n && line[i] == '"' && line[i + 1] == '"' && line[i + 2] == '"') {
            tok[i] = tok[i + 1] = tok[i + 2] = TOK_STRING;
            state = ML_TRIPLE_DQ;
            i += 3;
            continue;
        }
        if (i + 2 < n && line[i] == '\'' && line[i + 1] == '\'' && line[i + 2] == '\'') {
            tok[i] = tok[i + 1] = tok[i + 2] = TOK_STRING;
            state = ML_TRIPLE_SQ;
            i += 3;
            continue;
        }

        if (line[i] == '"' || line[i] == '\'') {
            char q = line[i];
            tok[i++] = TOK_STRING;
            while (i < n) {
                tok[i] = TOK_STRING;
                if (line[i] == '\\' && i + 1 < n) tok[++i] = TOK_STRING;
                else if (line[i] == q) { i++; break; }
                i++;
            }
            continue;
        }

        if (isdigit((unsigned char)line[i])) {
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '.' || line[i] == '_')) {
                tok[i++] = TOK_NUMBER;
            }
            continue;
        }

        if (isalpha((unsigned char)line[i]) || line[i] == '_') {
            size_t start = i;
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '_')) i++;
            std::string word = line.substr(start, i - start);
            uint8_t kind = TOK_DEFAULT;
            if (is_word_in_list(word, py_control, sizeof(py_control) / sizeof(py_control[0]))) kind = TOK_CONTROL;
            else if (is_word_in_list(word, py_kw, sizeof(py_kw) / sizeof(py_kw[0]))) kind = TOK_KEYWORD;
            else if (is_word_in_list(word, py_types, sizeof(py_types) / sizeof(py_types[0]))) kind = TOK_TYPE;
            else if (i < n && line[i] == '(') kind = TOK_FUNCTION;
            for (size_t k = start; k < i; k++) tok[k] = kind;
            continue;
        }

        i++;
    }
}

static void tokenize_json_line(const std::string& line, uint8_t state, std::vector<uint8_t>& tok) {
    size_t n = line.size();
    size_t i = 0;

    while (i < n) {
        if (state == ML_BLOCK_COMMENT) {
            if (i + 1 < n && line[i] == '*' && line[i + 1] == '/') {
                tok[i] = tok[i + 1] = TOK_COMMENT;
                state = ML_NORMAL;
                i += 2;
            } else {
                tok[i++] = TOK_COMMENT;
            }
            continue;
        }
        if (i + 1 < n && line[i] == '/' && line[i + 1] == '/') {
            for (size_t k = i; k < n; k++) tok[k] = TOK_COMMENT;
            return;
        }
        if (line[i] == '"') {
            size_t start = i++;
            while (i < n) {
                if (line[i] == '\\' && i + 1 < n) i += 2;
                else if (line[i] == '"') { i++; break; }
                else i++;
            }
            size_t look = i;
            while (look < n && (line[look] == ' ' || line[look] == '\t')) look++;
            uint8_t kind = (look < n && line[look] == ':') ? TOK_TYPE : TOK_STRING;
            for (size_t k = start; k < i; k++) tok[k] = kind;
            continue;
        }
        if (isdigit((unsigned char)line[i]) || (line[i] == '-' && i + 1 < n && isdigit((unsigned char)line[i + 1]))) {
            tok[i++] = TOK_NUMBER;
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '.' || line[i] == '+' || line[i] == '-')) {
                tok[i++] = TOK_NUMBER;
            }
            continue;
        }
        if (isalpha((unsigned char)line[i])) {
            size_t start = i;
            while (i < n && isalpha((unsigned char)line[i])) i++;
            std::string word = line.substr(start, i - start);
            if (word == "true" || word == "false" || word == "null") {
                for (size_t k = start; k < i; k++) tok[k] = TOK_KEYWORD;
            }
            continue;
        }
        i++;
    }
}

static void tokenize_markdown_line(const std::string& line, uint8_t state, std::vector<uint8_t>& tok) {
    size_t n = line.size();
    size_t first = 0;
    while (first < n && (line[first] == ' ' || line[first] == '\t')) first++;

    if (first + 2 < n && line[first] == '`' && line[first + 1] == '`' && line[first + 2] == '`') {
        for (size_t k = first; k < n; k++) tok[k] = TOK_PREPROC;
        return;
    }
    if (state == ML_CODE_FENCE) {
        for (size_t k = 0; k < n; k++) tok[k] = TOK_STRING;
        return;
    }
    if (first < n && line[first] == '#') {
        for (size_t k = first; k < n; k++) tok[k] = TOK_HEADING;
        return;
    }
    if (first < n && line[first] == '>') {
        for (size_t k = first; k < n; k++) tok[k] = TOK_COMMENT;
        return;
    }

    size_t i = first;
    if (i + 1 < n && (line[i] == '-' || line[i] == '*' || line[i] == '+') && line[i + 1] == ' ') {
        tok[i] = TOK_CONTROL;
    }

    while (i < n) {
        if (line[i] == '`') {
            size_t start = i++;
            while (i < n && line[i] != '`') i++;
            if (i < n) i++;
            for (size_t k = start; k < i; k++) tok[k] = TOK_STRING;
            continue;
        }
        i++;
    }
}

static void tokenize_script_line(const std::string& line, std::vector<uint8_t>& tok) {
    size_t n = line.size();
    size_t i = 0;
    while (i < n) {
        if (line[i] == '#') {
            for (size_t k = i; k < n; k++) tok[k] = TOK_COMMENT;
            return;
        }
        if (line[i] == '"' || line[i] == '\'') {
            char q = line[i];
            tok[i++] = TOK_STRING;
            while (i < n) {
                tok[i] = TOK_STRING;
                if (line[i] == '\\' && i + 1 < n) tok[++i] = TOK_STRING;
                else if (line[i] == q) { i++; break; }
                i++;
            }
            continue;
        }
        if (line[i] == '$') {
            size_t start = i++;
            while (i < n && (isalnum((unsigned char)line[i]) || line[i] == '_' || line[i] == '{' || line[i] == '}')) i++;
            for (size_t k = start; k < i; k++) tok[k] = TOK_TYPE;
            continue;
        }
        if (isdigit((unsigned char)line[i])) {
            while (i < n && (isdigit((unsigned char)line[i]) || line[i] == '.')) tok[i++] = TOK_NUMBER;
            continue;
        }
        i++;
    }
}

static void tokenize_explorer_line(const std::string& line, std::vector<uint8_t>& tok) {
    size_t n = line.size();
    if (n == 0) return;
    if (line[0] == '"') {
        for (size_t k = 0; k < n; k++) tok[k] = TOK_COMMENT;
        return;
    }
    if (line.back() == '/' || line.back() == '\\') {
        for (size_t k = 0; k < n; k++) tok[k] = TOK_HEADING;
        return;
    }
    size_t dot = line.find_last_of('.');
    if (dot != std::string::npos) {
        std::string ext = line.substr(dot);
        if (ext == ".cpp" || ext == ".c" || ext == ".hpp" || ext == ".h" || ext == ".py") {
            for (size_t k = 0; k < n; k++) tok[k] = TOK_FUNCTION;
        }
    }
}

static void tokenize_compiler_line(const std::string& line, std::vector<uint8_t>& tok) {
    std::string low = to_lower_ascii(line);
    if (low.find("error") != std::string::npos || low.find("fatal") != std::string::npos) {
        for (size_t k = 0; k < line.size(); k++) tok[k] = TOK_CONTROL;
    } else if (low.find("warning") != std::string::npos) {
        for (size_t k = 0; k < line.size(); k++) tok[k] = TOK_STRING;
    } else if (!line.empty() && line[0] == '$') {
        for (size_t k = 0; k < line.size(); k++) tok[k] = TOK_HEADING;
    }
}

void tokenize_line(const std::string& line, filetype_t ft, uint8_t start_state, std::vector<uint8_t>& out_tokens) {
    out_tokens.assign(line.size(), TOK_DEFAULT);
    if (line.empty() || ft == FT_PLAIN) {
        return;
    }

    switch (ft) {
    case FT_CPP:      tokenize_cpp_line(line, start_state, out_tokens); break;
    case FT_PYTHON:   tokenize_python_line(line, start_state, out_tokens); break;
    case FT_JSON:     tokenize_json_line(line, start_state, out_tokens); break;
    case FT_MARKDOWN: tokenize_markdown_line(line, start_state, out_tokens); break;
    case FT_SCRIPT:   tokenize_script_line(line, out_tokens); break;
    case FT_EXPLORER: tokenize_explorer_line(line, out_tokens); break;
    case FT_COMPILER: tokenize_compiler_line(line, out_tokens); break;
    default:          break;
    }
}

bool find_matching_bracket(const std::vector<std::string>& lines, int row, int col, int& out_row, int& out_col) {
    if (row < 0 || row >= (int)lines.size()) return false;
    const std::string& start_line = lines[row];
    if (col < 0 || col >= (int)start_line.size()) return false;

    char ch = start_line[col];
    char target = 0;
    int dir = 0;

    if (ch == '(') { target = ')'; dir = 1; }
    else if (ch == '[') { target = ']'; dir = 1; }
    else if (ch == '{') { target = '}'; dir = 1; }
    else if (ch == ')') { target = '('; dir = -1; }
    else if (ch == ']') { target = '['; dir = -1; }
    else if (ch == '}') { target = '{'; dir = -1; }
    else return false;

    int depth = 1;
    int r = row;
    int c = col + dir;
    int scanned_lines = 0;
    const int max_scan_lines = 2000;

    if (dir == 1) {
        while (r < (int)lines.size() && scanned_lines < max_scan_lines) {
            const std::string& ln = lines[r];
            while (c < (int)ln.size()) {
                char cur = ln[c];
                if (cur == ch) {
                    depth++;
                } else if (cur == target) {
                    depth--;
                    if (depth == 0) {
                        out_row = r;
                        out_col = c;
                        return true;
                    }
                }
                c++;
            }
            r++;
            c = 0;
            scanned_lines++;
        }
    } else {
        while (r >= 0 && scanned_lines < max_scan_lines) {
            const std::string& ln = lines[r];
            if (r != row) {
                c = (int)ln.size() - 1;
            }
            while (c >= 0) {
                char cur = ln[c];
                if (cur == ch) {
                    depth++;
                } else if (cur == target) {
                    depth--;
                    if (depth == 0) {
                        out_row = r;
                        out_col = c;
                        return true;
                    }
                }
                c--;
            }
            r--;
            scanned_lines++;
        }
    }

    return false;
}

