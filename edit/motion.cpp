#include "motion.hpp"
#include "../common/clipboard.hpp"
#include "../common/utf8.hpp"
#include "../view/syntax.hpp"

#include <algorithm>
#include <ctype.h>
#include <limits.h>
#include <string.h>

static int char_word_class(unsigned char c) {
    if (c == ' ' || c == '\t') return 0;
    if (isalnum(c) || c == '_' || c >= 0x80) return 1;
    return 2;
}

static int first_non_blank_col(const std::string& line) {
    int i = 0;
    while (i < (int)line.size() && (line[i] == ' ' || line[i] == '\t')) {
        i++;
    }
    return i;
}

static cursor_pos_t step_word_forward(const std::vector<std::string>& lines, cursor_pos_t pos) {
    int nlines = (int)lines.size();
    if (nlines == 0) return { 0, 0 };

    int r = pos.row;
    int c = utf8_snap_left(lines[r], pos.col);
    const std::string* ln = &lines[r];

    if (c < (int)ln->size()) {
        int cls = char_word_class((unsigned char)(*ln)[c]);
        if (cls != 0) {
            while (c < (int)ln->size() && char_word_class((unsigned char)(*ln)[c]) == cls) {
                c = utf8_next_idx(*ln, c);
            }
        }
        while (c < (int)ln->size() && char_word_class((unsigned char)(*ln)[c]) == 0) {
            c = utf8_next_idx(*ln, c);
        }
        if (c < (int)ln->size()) {
            return { r, c };
        }
    }

    while (r + 1 < nlines) {
        r++;
        ln = &lines[r];
        if (ln->empty()) {
            return { r, 0 };
        }
        c = 0;
        while (c < (int)ln->size() && char_word_class((unsigned char)(*ln)[c]) == 0) {
            c = utf8_next_idx(*ln, c);
        }
        if (c < (int)ln->size()) {
            return { r, c };
        }
    }

    return { nlines - 1, utf8_last_char_idx(lines[nlines - 1]) };
}

static cursor_pos_t step_word_backward(const std::vector<std::string>& lines, cursor_pos_t pos) {
    if (lines.empty()) return { 0, 0 };
    int r = pos.row;
    int c = utf8_snap_left(lines[r], pos.col);

    if (c > 0) {
        c = utf8_prev_idx(lines[r], c);
    } else {
        if (r == 0) return { 0, 0 };
        r--;
        if (lines[r].empty()) return { r, 0 };
        c = utf8_last_char_idx(lines[r]);
    }

    while (true) {
        const std::string& ln = lines[r];
        while (c >= 0 && c < (int)ln.size() && char_word_class((unsigned char)ln[c]) == 0) {
            if (c == 0) {
                c = -1;
                break;
            }
            c = utf8_prev_idx(ln, c);
        }
        if (c >= 0 && c < (int)ln.size()) break;
        if (r == 0) return { 0, 0 };
        r--;
        if (lines[r].empty()) return { r, 0 };
        c = utf8_last_char_idx(lines[r]);
    }

    const std::string& ln = lines[r];
    int cls = char_word_class((unsigned char)ln[c]);
    while (c > 0) {
        int prv = utf8_prev_idx(ln, c);
        if (char_word_class((unsigned char)ln[prv]) != cls) break;
        c = prv;
    }
    return { r, c };
}

static cursor_pos_t step_word_end(const std::vector<std::string>& lines, cursor_pos_t pos) {
    int nlines = (int)lines.size();
    if (nlines == 0) return { 0, 0 };

    int r = pos.row;
    int c = utf8_next_idx(lines[r], pos.col);

    while (r < nlines) {
        const std::string& ln = lines[r];
        while (c < (int)ln.size() && char_word_class((unsigned char)ln[c]) == 0) {
            c = utf8_next_idx(ln, c);
        }
        if (c < (int)ln.size()) {
            int cls = char_word_class((unsigned char)ln[c]);
            while (true) {
                int nxt = utf8_next_idx(ln, c);
                if (nxt >= (int)ln.size() || char_word_class((unsigned char)ln[nxt]) != cls) break;
                c = nxt;
            }
            return { r, c };
        }
        r++;
        c = 0;
    }

    return { nlines - 1, utf8_last_char_idx(lines[nlines - 1]) };
}

static bool is_blank_line(const std::string& s) {
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != ' ' && s[i] != '\t') return false;
    }
    return true;
}

bool compute_motion_target(
    const editor_t& editor,
    int motion_key,
    int count,
    cursor_pos_t& out_target,
    bool& out_linewise,
    bool& out_inclusive
) {
    if (count < 1) count = 1;
    const std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int nlines = (int)lines.size();
    cursor_pos_t cur = { editor.viewport.cursor_row, editor.viewport.cursor_col };
    out_target = cur;
    out_linewise = false;
    out_inclusive = false;

    switch (motion_key) {
    case 'h': {
        const std::string& ln = lines[cur.row];
        int c = cur.col;
        for (int i = 0; i < count && c > 0; i++) {
            c = utf8_prev_idx(ln, c);
        }
        out_target.col = c;
        return true;
    }

    case 'l': {
        const std::string& ln = lines[cur.row];
        int limit = (editor.pending_op == 0) ? utf8_last_char_idx(ln) : (int)ln.size();
        int c = cur.col;
        for (int i = 0; i < count && c < limit; i++) {
            c = utf8_next_idx(ln, c);
        }
        if (c > limit) c = limit;
        out_target.col = c;
        return true;
    }

    case 'j':
        out_linewise = true;
        out_target.row = std::min(nlines - 1, cur.row + count);
        out_target.col = visual_col_to_byte_col(lines[out_target.row], editor.viewport.preferred_col, editor.config.tab_size);
        return true;

    case 'k':
        out_linewise = true;
        out_target.row = std::max(0, cur.row - count);
        out_target.col = visual_col_to_byte_col(lines[out_target.row], editor.viewport.preferred_col, editor.config.tab_size);
        return true;

    case '0':
        out_target.col = 0;
        return true;

    case '^':
    case '_':
        out_target.col = first_non_blank_col(lines[cur.row]);
        return true;

    case '$':
        out_target.col = utf8_last_char_idx(lines[cur.row]);
        out_inclusive = true;
        return true;

    case 'w': {
        int start_r = cur.row;
        for (int i = 0; i < count; i++) {
            if (editor.pending_op == 'c' && i == count - 1) {
                const std::string& ln = lines[out_target.row];
                if (out_target.col < (int)ln.size() && char_word_class((unsigned char)ln[out_target.col]) != 0) {
                    int cls = char_word_class((unsigned char)ln[out_target.col]);
                    while (true) {
                        int nxt = utf8_next_idx(ln, out_target.col);
                        if (nxt >= (int)ln.size() || char_word_class((unsigned char)ln[nxt]) != cls) break;
                        out_target.col = nxt;
                    }
                    out_inclusive = true;
                    break;
                }
            }
            cursor_pos_t prev = out_target;
            out_target = step_word_forward(lines, out_target);

            // For operators like `dw` / `yw`: don't eat newline when crossing to next line,
            // and include final char when hitting EOF on the last word!
            if (editor.pending_op != 0 && i == count - 1) {
                if (out_target.row > prev.row && prev.row == start_r && !lines[prev.row].empty()) {
                    out_target = { prev.row, utf8_last_char_idx(lines[prev.row]) };
                    out_inclusive = true;
                } else if (out_target.row == nlines - 1 &&
                           out_target.col == utf8_last_char_idx(lines[nlines - 1]) &&
                           (prev.row < out_target.row || prev.col <= out_target.col)) {
                    // Check if step_word_forward clamped at EOF instead of landing on a new word start
                    const std::string& last_ln = lines[nlines - 1];
                    if (!last_ln.empty()) {
                        int after_prev = utf8_next_idx(lines[prev.row], prev.col);
                        bool hit_eof = (prev.row == nlines - 1 && after_prev >= (int)last_ln.size());
                        if (!hit_eof && prev.row == nlines - 1) {
                            int cls = char_word_class((unsigned char)last_ln[prev.col]);
                            int scan = prev.col;
                            while (scan < (int)last_ln.size() && char_word_class((unsigned char)last_ln[scan]) == cls) {
                                scan = utf8_next_idx(last_ln, scan);
                            }
                            while (scan < (int)last_ln.size() && char_word_class((unsigned char)last_ln[scan]) == 0) {
                                scan = utf8_next_idx(last_ln, scan);
                            }
                            if (scan >= (int)last_ln.size()) hit_eof = true;
                        }
                        if (hit_eof) {
                            out_inclusive = true;
                        }
                    }
                }
            }
        }
        return true;
    }

    case 'b':
        for (int i = 0; i < count; i++) {
            out_target = step_word_backward(lines, out_target);
        }
        return true;

    case 'e':
        for (int i = 0; i < count; i++) {
            out_target = step_word_end(lines, out_target);
        }
        out_inclusive = true;
        return true;

    case 'G':
        out_linewise = true;
        if (editor.count_prefix > 0 || editor.op_count > 0) {
            out_target.row = std::max(0, std::min(nlines - 1, count - 1));
        } else {
            out_target.row = nlines - 1;
        }
        out_target.col = first_non_blank_col(lines[out_target.row]);
        return true;

    case '{': {
        int r = cur.row;
        for (int i = 0; i < count; i++) {
            while (r > 0 && is_blank_line(lines[r - 1])) r--;
            while (r > 0 && !is_blank_line(lines[r - 1])) r--;
            if (r > 0) r--;
        }
        out_target = { r, 0 };
        return true;
    }

    case '}': {
        int r = cur.row;
        for (int i = 0; i < count; i++) {
            while (r + 1 < nlines && is_blank_line(lines[r + 1])) r++;
            while (r + 1 < nlines && !is_blank_line(lines[r + 1])) r++;
            if (r + 1 < nlines) r++;
        }
        out_target = { r, 0 };
        return true;
    }

    case '%': {
        const std::string& ln = lines[cur.row];
        int bc = cur.col;
        while (bc < (int)ln.size()) {
            char ch = ln[bc];
            if (ch == '(' || ch == ')' || ch == '[' || ch == ']' || ch == '{' || ch == '}') {
                break;
            }
            bc++;
        }
        int mr = -1, mc = -1;
        if (bc < (int)ln.size() && find_matching_bracket(lines, cur.row, bc, mr, mc)) {
            out_target = { mr, mc };
            out_inclusive = true;
            return true;
        }
        return false;
    }

    default:
        return false;
    }
}

void move_cursor_vertical(editor_t& editor, int delta_rows) {
    int nlines = (int)editor.viewport.buffer.lines.size();
    if (nlines == 0) return;

    int target_row = editor.viewport.cursor_row + delta_rows;
    if (target_row < 0) target_row = 0;
    if (target_row >= nlines) target_row = nlines - 1;

    editor.viewport.cursor_row = target_row;
    const std::string& ln = editor.viewport.buffer.lines[target_row];
    if (editor.viewport.preferred_col >= INT_MAX / 4) {
        editor.viewport.cursor_col = (int)ln.size();
    } else {
        editor.viewport.cursor_col = visual_col_to_byte_col(ln, editor.viewport.preferred_col, editor.config.tab_size);
    }
    editor_clamp_cursor(editor);
}

static std::string make_indent_unit(const editor_config_t& cfg) {
    if (cfg.expand_tab) {
        return std::string((size_t)(cfg.tab_size > 0 ? cfg.tab_size : 4), ' ');
    }
    return "\t";
}

void indent_lines(editor_t& editor, int start_row, int end_row, bool increase) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int nlines = (int)lines.size();
    if (nlines == 0) return;

    if (start_row > end_row) std::swap(start_row, end_row);
    start_row = std::max(0, start_row);
    end_row = std::min(nlines - 1, end_row);

    editor_save_undo(editor);
    std::string unit = make_indent_unit(editor.config);
    int tab_w = editor.config.tab_size > 0 ? editor.config.tab_size : 4;

    for (int r = start_row; r <= end_row; r++) {
        std::string& ln = lines[r];
        if (increase) {
            if (!ln.empty()) {
                ln.insert(0, unit);
            }
        } else {
            if (!ln.empty() && ln[0] == '\t') {
                ln.erase(0, 1);
            } else {
                int remove_cnt = 0;
                while (remove_cnt < tab_w && remove_cnt < (int)ln.size() && ln[remove_cnt] == ' ') {
                    remove_cnt++;
                }
                if (remove_cnt > 0) {
                    ln.erase(0, (size_t)remove_cnt);
                }
            }
        }
    }

    editor.viewport.buffer.modified = true;
    editor.viewport.cursor_row = start_row;
    editor.viewport.cursor_col = first_non_blank_col(lines[start_row]);
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);
}

void delete_text_range(
    editor_t& editor,
    cursor_pos_t a,
    cursor_pos_t b,
    bool linewise,
    bool inclusive,
    bool yank_deleted
) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    if (lines.empty()) return;

    if (a.row > b.row || (a.row == b.row && a.col > b.col)) {
        std::swap(a, b);
    }

    a.row = std::max(0, std::min((int)lines.size() - 1, a.row));
    b.row = std::max(0, std::min((int)lines.size() - 1, b.row));

    if (linewise) {
        std::string yanked;
        for (int r = a.row; r <= b.row; r++) {
            yanked += lines[r];
            if (r < b.row) yanked += '\n';
        }
        if (yank_deleted) {
            clipboard_set(yanked, true, editor.config.sync_clipboard);
        }

        lines.erase(lines.begin() + a.row, lines.begin() + b.row + 1);
        if (lines.empty()) {
            lines.push_back("");
        }

        editor.viewport.cursor_row = std::min(a.row, (int)lines.size() - 1);
        editor.viewport.cursor_col = first_non_blank_col(lines[editor.viewport.cursor_row]);
        editor.viewport.buffer.modified = true;
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
        return;
    }

    a.col = utf8_snap_left(lines[a.row], std::max(0, std::min((int)lines[a.row].size(), a.col)));
    int end_col = inclusive ? utf8_next_idx(lines[b.row], b.col) : utf8_snap_left(lines[b.row], b.col);
    end_col = std::max(0, std::min((int)lines[b.row].size(), end_col));

    if (a.row == b.row) {
        if (end_col <= a.col) return;
        std::string yanked = lines[a.row].substr((size_t)a.col, (size_t)(end_col - a.col));
        if (yank_deleted) {
            clipboard_set(yanked, false, editor.config.sync_clipboard);
        }
        lines[a.row].erase((size_t)a.col, (size_t)(end_col - a.col));
    } else {
        std::string yanked = lines[a.row].substr((size_t)a.col) + "\n";
        for (int r = a.row + 1; r < b.row; r++) {
            yanked += lines[r] + "\n";
        }
        yanked += lines[b.row].substr(0, (size_t)end_col);
        if (yank_deleted) {
            clipboard_set(yanked, false, editor.config.sync_clipboard);
        }

        std::string tail = lines[b.row].substr((size_t)end_col);
        lines[a.row] = lines[a.row].substr(0, (size_t)a.col) + tail;
        lines.erase(lines.begin() + a.row + 1, lines.begin() + b.row + 1);
    }

    editor.viewport.cursor_row = a.row;
    editor.viewport.cursor_col = a.col;
    editor.viewport.buffer.modified = true;
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);
}

void join_lines_at_cursor(editor_t& editor, int count) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int r = editor.viewport.cursor_row;
    if (r + 1 >= (int)lines.size()) return;

    int joins = std::max(1, count > 1 ? count - 1 : 1);
    editor_save_undo(editor);

    for (int i = 0; i < joins && r + 1 < (int)lines.size(); i++) {
        std::string& cur = lines[r];
        std::string next = lines[r + 1];
        int trim = first_non_blank_col(next);
        std::string trimmed = next.substr((size_t)trim);

        int join_col = (int)cur.size();
        if (!cur.empty() && !trimmed.empty() && cur.back() != ' ' && cur.back() != '\t') {
            cur += ' ';
            join_col = (int)cur.size() - 1;
        }
        cur += trimmed;
        lines.erase(lines.begin() + r + 1);
        editor.viewport.cursor_col = join_col;
    }

    editor.viewport.buffer.modified = true;
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);
}

static char matching_close_delim(char open_ch) {
    switch (open_ch) {
    case '(': return ')';
    case '[': return ']';
    case '{': return '}';
    case '"': return '"';
    case '\'': return '\'';
    default: return 0;
    }
}

static bool is_closing_delim(char ch) {
    return ch == ')' || ch == ']' || ch == '}' || ch == '"' || ch == '\'';
}

void insert_char_smart(editor_t& editor, char ch, bool suppress_autopairs) {
    std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
    int col = utf8_snap_left(line, editor.viewport.cursor_col);
    editor.viewport.cursor_col = col;

    // Electric '}' auto-dedent on pure-whitespace line
    if (ch == '}' && editor.config.auto_indent && !suppress_autopairs) {
        bool only_ws = true;
        for (int i = 0; i < col; i++) {
            if (line[i] != ' ' && line[i] != '\t') {
                only_ws = false;
                break;
            }
        }
        if (only_ws && col > 0) {
            if (line[0] == '\t') {
                line.erase(0, 1);
                col--;
            } else {
                int tab_w = editor.config.tab_size > 0 ? editor.config.tab_size : 4;
                int rem = std::min(tab_w, col);
                int actual = 0;
                while (actual < rem && line[actual] == ' ') actual++;
                if (actual > 0) {
                    line.erase(0, (size_t)actual);
                    col -= actual;
                }
            }
            editor.viewport.cursor_col = col;
        }
    }

    if (editor.config.auto_pairs && !suppress_autopairs && is_closing_delim(ch)) {
        if (col < (int)line.size() && line[col] == ch) {
            editor.viewport.cursor_col++;
            editor_update_preferred_col(editor);
            return;
        }
    }

    line.insert((size_t)col, 1, ch);
    editor.viewport.cursor_col++;
    editor.viewport.buffer.modified = true;

    if (editor.config.auto_pairs && !suppress_autopairs) {
        char close_ch = matching_close_delim(ch);
        if (close_ch != 0) {
            bool next_is_word = (editor.viewport.cursor_col < (int)line.size() &&
                                 (isalnum((unsigned char)line[editor.viewport.cursor_col]) ||
                                  line[editor.viewport.cursor_col] == '_'));
            bool prev_is_word = ((ch == '\'' || ch == '"') && col > 0 &&
                                 isalnum((unsigned char)line[col - 1]));
            if (!next_is_word && !prev_is_word) {
                line.insert((size_t)editor.viewport.cursor_col, 1, close_ch);
            }
        }
    }

    editor_update_preferred_col(editor);
}

void insert_utf8_smart(editor_t& editor, const char* utf8_str, bool suppress_autopairs) {
    if (!utf8_str || !*utf8_str) return;
    size_t len = strlen(utf8_str);
    if (len == 1 && (unsigned char)utf8_str[0] < 0x80) {
        insert_char_smart(editor, utf8_str[0], suppress_autopairs);
        return;
    }

    std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
    int col = utf8_snap_left(line, editor.viewport.cursor_col);
    line.insert((size_t)col, utf8_str, len);
    editor.viewport.cursor_col = col + (int)len;
    editor.viewport.buffer.modified = true;
    editor_update_preferred_col(editor);
}

void insert_newline_smart(editor_t& editor, bool suppress_autoindent) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int row = editor.viewport.cursor_row;
    int col = utf8_snap_left(lines[row], editor.viewport.cursor_col);

    std::string before = lines[row].substr(0, (size_t)col);
    std::string after = lines[row].substr((size_t)col);

    std::string base_indent;
    if (editor.config.auto_indent && !suppress_autoindent) {
        size_t i = 0;
        while (i < before.size() && (before[i] == ' ' || before[i] == '\t')) {
            base_indent += before[i++];
        }
    }

    char prev_ch = 0;
    for (int i = (int)before.size() - 1; i >= 0; i--) {
        if (before[i] != ' ' && before[i] != '\t') {
            prev_ch = before[i];
            break;
        }
    }
    char next_ch = (!after.empty()) ? after[0] : 0;

    lines[row] = before;
    std::string unit = make_indent_unit(editor.config);

    if (editor.config.auto_indent && !suppress_autoindent &&
        ((prev_ch == '{' && next_ch == '}') ||
         (prev_ch == '[' && next_ch == ']') ||
         (prev_ch == '(' && next_ch == ')'))) {
        std::string inner_indent = base_indent + unit;
        lines.insert(lines.begin() + row + 1, inner_indent);
        lines.insert(lines.begin() + row + 2, base_indent + after);
        editor.viewport.cursor_row = row + 1;
        editor.viewport.cursor_col = (int)inner_indent.size();
    } else {
        std::string next_indent = base_indent;
        if (editor.config.auto_indent && !suppress_autoindent) {
            bool opens_block = (prev_ch == '{' || prev_ch == '(' || prev_ch == '[' ||
                                (editor.viewport.filetype == FT_PYTHON && prev_ch == ':'));
            if (opens_block) {
                next_indent += unit;
            }
        }
        size_t trim = 0;
        if (!next_indent.empty()) {
            while (trim < after.size() && (after[trim] == ' ' || after[trim] == '\t')) trim++;
        }
        lines.insert(lines.begin() + row + 1, next_indent + after.substr(trim));
        editor.viewport.cursor_row = row + 1;
        editor.viewport.cursor_col = (int)next_indent.size();
    }

    editor.viewport.buffer.modified = true;
    editor_update_preferred_col(editor);
}

void backspace_smart(editor_t& editor) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int row = editor.viewport.cursor_row;
    int col = utf8_snap_left(lines[row], editor.viewport.cursor_col);

    if (col > 0) {
        std::string& line = lines[row];

        if (editor.config.auto_pairs && col < (int)line.size()) {
            char close_expected = matching_close_delim(line[col - 1]);
            if (close_expected != 0 && line[col] == close_expected) {
                line.erase((size_t)(col - 1), 2);
                editor.viewport.cursor_col = col - 1;
                editor.viewport.buffer.modified = true;
                editor_update_preferred_col(editor);
                return;
            }
        }

        if (editor.config.expand_tab && editor.config.tab_size > 1) {
            bool all_spaces = true;
            for (int i = 0; i < col; i++) {
                if (line[i] != ' ') {
                    all_spaces = false;
                    break;
                }
            }
            if (all_spaces) {
                int tab_w = editor.config.tab_size;
                int del_cnt = ((col - 1) % tab_w) + 1;
                line.erase((size_t)(col - del_cnt), (size_t)del_cnt);
                editor.viewport.cursor_col = col - del_cnt;
                editor.viewport.buffer.modified = true;
                editor_update_preferred_col(editor);
                return;
            }
        }

        int prev_byte = utf8_prev_idx(line, col);
        line.erase((size_t)prev_byte, (size_t)(col - prev_byte));
        editor.viewport.cursor_col = prev_byte;
        editor.viewport.buffer.modified = true;
    } else if (row > 0) {
        std::string cur_line = lines[row];
        lines.erase(lines.begin() + row);
        editor.viewport.cursor_row = row - 1;
        editor.viewport.cursor_col = (int)lines[row - 1].size();
        lines[row - 1] += cur_line;
        editor.viewport.buffer.modified = true;
    }

    editor_update_preferred_col(editor);
}

void delete_forward_char(editor_t& editor) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int row = editor.viewport.cursor_row;
    std::string& line = lines[row];
    int col = utf8_snap_left(line, editor.viewport.cursor_col);

    if (col < (int)line.size()) {
        int nxt = utf8_next_idx(line, col);
        line.erase((size_t)col, (size_t)(nxt - col));
        editor.viewport.cursor_col = col;
        editor.viewport.buffer.modified = true;
    } else if (row + 1 < (int)lines.size()) {
        line += lines[row + 1];
        lines.erase(lines.begin() + row + 1);
        editor.viewport.buffer.modified = true;
    }
}

void insert_tab_smart(editor_t& editor) {
    if (editor.config.expand_tab) {
        std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        int tab_w = editor.config.tab_size > 0 ? editor.config.tab_size : 4;
        int vcol = byte_col_to_visual_col(line, editor.viewport.cursor_col, tab_w);
        int spaces = tab_w - (vcol % tab_w);
        line.insert((size_t)editor.viewport.cursor_col, (size_t)spaces, ' ');
        editor.viewport.cursor_col += spaces;
    } else {
        std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        line.insert((size_t)editor.viewport.cursor_col, 1, '\t');
        editor.viewport.cursor_col += 1;
    }
    editor.viewport.buffer.modified = true;
    editor_update_preferred_col(editor);
}
