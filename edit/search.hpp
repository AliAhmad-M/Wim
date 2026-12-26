#pragma once

#include "editor.hpp"
#include "motion.hpp"

// Copy text range [a, b] into clipboard (internal + optional Windows clipboard)
void yank_text_range(
    editor_t& editor,
    cursor_pos_t a,
    cursor_pos_t b,
    bool linewise,
    bool inclusive
);

// Paste from clipboard into buffer (works in Normal mode `p`/`P` and Insert mode `Ctrl+V`)
void paste_from_clipboard(editor_t& editor, bool paste_after, int count);

// Execute an operator/key while in VISUAL or VISUAL_LINE mode; returns true if handled
bool handle_visual_action(editor_t& editor, int key);

// Search forward or backward for `editor.search_query`
bool editor_find_match(editor_t& editor, bool forward, bool include_current = false);

// Execute `:s/old/new/[gi]` on [start_row, end_row]
bool editor_execute_substitute(editor_t& editor, const std::string& expr, int start_row, int end_row);

