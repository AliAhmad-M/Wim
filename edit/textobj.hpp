#pragma once

#include "motion.hpp"

typedef struct {
    bool valid;
    bool empty_spot;        // True for empty delimiters like `""` or `()` on `ci"` / `ci(`
    bool empty_block_lines; // True for `{\n}` on `ci{` where a new indented inner line should open
    bool linewise;
    bool inclusive;
    cursor_pos_t start;
    cursor_pos_t end;
} text_object_range_t;

// Resolve a Vim text object (`iw`, `aw`, `i"`, `a"`, `i(`, `a(`, `i{`, `a{`, `i[`, `a[`, `i<`, `a<`, etc.)
text_object_range_t compute_text_object(
    const std::vector<std::string>& lines,
    int row,
    int col,
    bool inner,
    char obj_key
);

// Toggle single-line comments (`//` or `#` depending on active filetype) across [start_row, end_row]
void toggle_line_comments(editor_t& editor, int start_row, int end_row);

