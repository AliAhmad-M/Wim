#pragma once

#include <stdint.h>
#include <string>
#include <vector>

typedef enum {
    FT_PLAIN = 0,
    FT_CPP,
    FT_PYTHON,
    FT_JSON,
    FT_MARKDOWN,
    FT_SCRIPT,
    FT_EXPLORER,
    FT_COMPILER
} filetype_t;

typedef enum {
    TOK_DEFAULT = 0,
    TOK_KEYWORD,
    TOK_TYPE,
    TOK_CONTROL,
    TOK_PREPROC,
    TOK_STRING,
    TOK_CHAR,
    TOK_COMMENT,
    TOK_NUMBER,
    TOK_FUNCTION,
    TOK_HEADING,
    TOK_OPERATOR
} token_type_t;

typedef enum {
    ML_NORMAL = 0,
    ML_BLOCK_COMMENT = 1,
    ML_TRIPLE_DQ = 2,
    ML_TRIPLE_SQ = 3,
    ML_CODE_FENCE = 4
} multiline_state_t;

// Detect filetype from filename / extension
filetype_t detect_filetype(const std::string& filename);

// Human-readable filetype label for status bar
const char* filetype_name(filetype_t ft);

// Compute starting multiline lexer state for every line in the buffer
void compute_line_states(const std::vector<std::string>& lines, filetype_t ft, std::vector<uint8_t>& out_states);

// Tokenize a single line into per-byte token_type_t attributes
void tokenize_line(const std::string& line, filetype_t ft, uint8_t start_state, std::vector<uint8_t>& out_tokens);

// Map a token_type_t to its ANSI foreground color sequence
const char* token_ansi_color(uint8_t tok);

// Find matching bracket for '(', ')', '[', ']', '{', '}' at (row, col)
bool find_matching_bracket(const std::vector<std::string>& lines, int row, int col, int& out_row, int& out_col);

