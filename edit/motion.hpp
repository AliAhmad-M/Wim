#pragma once

#include "editor.hpp"

typedef struct {
    int row;
    int col;
} cursor_pos_t;

// Compute target cursor position for a motion key repeated `count` times
bool compute_motion_target(
    const editor_t& editor,
    int motion_key,
    int count,
    cursor_pos_t& out_target,
    bool& out_linewise,
    bool& out_inclusive
);

// Move cursor vertically while preserving preferred visual column
void move_cursor_vertical(editor_t& editor, int delta_rows);

// Indent or unindent lines [start_row, end_row] inclusive
void indent_lines(editor_t& editor, int start_row, int end_row, bool increase);

// Delete text between two positions (optionally yanking to clipboard)
void delete_text_range(
    editor_t& editor,
    cursor_pos_t a,
    cursor_pos_t b,
    bool linewise,
    bool inclusive,
    bool yank_deleted
);

// Join current line with following line(s)
void join_lines_at_cursor(editor_t& editor, int count);

// Smart Insert-mode operations (ASCII & multi-byte UTF-8 aware)
void insert_char_smart(editor_t& editor, char ch, bool suppress_autopairs);
void insert_utf8_smart(editor_t& editor, const char* utf8_str, bool suppress_autopairs);
void insert_newline_smart(editor_t& editor, bool suppress_autoindent);
void backspace_smart(editor_t& editor);
void delete_forward_char(editor_t& editor);
void insert_tab_smart(editor_t& editor);
