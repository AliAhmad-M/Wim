#include "textobj.hpp"
#include "../common/utf8.hpp"

#include <algorithm>
#include <ctype.h>
#include <limits.h>

static int word_cls(unsigned char c, bool big_word) {
    if (c == ' ' || c == '\t') return 0;
    if (big_word) return 1;
    if (isalnum(c) || c == '_' || c >= 0x80) return 1;
    return 2;
}

static bool is_only_ws(const std::string& s) {
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] != ' ' && s[i] != '\t') return false;
    }
    return true;
}

static int lead_ws_col(const std::string& s) {
    int i = 0;
    while (i < (int)s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return i;
}

static text_object_range_t resolve_word_object(
    const std::vector<std::string>& lines,
    int row,
    int col,
    bool inner,
    bool big_word
) {
    text_object_range_t res = {};
    const std::string& ln = lines[row];
    if (ln.empty()) {
        res.valid = true;
        res.empty_spot = true;
        res.start = { row, 0 };
        res.end = { row, 0 };
        return res;
    }

    col = std::max(0, std::min((int)ln.size() - 1, col));
    col = utf8_snap_left(ln, col);

    int cls = word_cls((unsigned char)ln[col], big_word);
    int left = col;
    while (left > 0) {
        int prev = utf8_prev_idx(ln, left);
        if (word_cls((unsigned char)ln[prev], big_word) != cls) break;
        left = prev;
    }

    int right = col;
    while (true) {
        int nxt = utf8_next_idx(ln, right);
        if (nxt >= (int)ln.size() || word_cls((unsigned char)ln[nxt], big_word) != cls) break;
        right = nxt;
    }

    if (!inner && cls != 0) {
        int after = utf8_next_idx(ln, right);
        if (after < (int)ln.size() && word_cls((unsigned char)ln[after], big_word) == 0) {
            while (after < (int)ln.size() && word_cls((unsigned char)ln[after], big_word) == 0) {
                right = after;
                after = utf8_next_idx(ln, right);
            }
        } else if (left > 0) {
            int before = utf8_prev_idx(ln, left);
            while (word_cls((unsigned char)ln[before], big_word) == 0) {
                left = before;
                if (left == 0) break;
                before = utf8_prev_idx(ln, left);
            }
        }
    }

    res.valid = true;
    res.inclusive = true;
    res.start = { row, left };
    res.end = { row, right };
    return res;
}

static text_object_range_t resolve_quote_object(
    const std::vector<std::string>& lines,
    int row,
    int col,
    bool inner,
    char qch
) {
    text_object_range_t res = {};
    const std::string& ln = lines[row];
    std::vector<int> qpos;
    for (int i = 0; i < (int)ln.size(); i++) {
        if (ln[i] == '\\' && i + 1 < (int)ln.size()) {
            i++;
            continue;
        }
        if (ln[i] == qch) {
            qpos.push_back(i);
        }
    }

    if (qpos.size() < 2) return res;

    int open_q = -1, close_q = -1;
    // 1. Check sequential quote pairs enclosing `col`
    for (size_t k = 0; k + 1 < qpos.size(); k += 2) {
        if (col >= qpos[k] && col <= qpos[k + 1]) {
            open_q = qpos[k];
            close_q = qpos[k + 1];
            break;
        }
    }
    // 2. Fallback: next sequential quote pair to the right on the current line
    if (open_q < 0) {
        for (size_t k = 0; k + 1 < qpos.size(); k += 2) {
            if (qpos[k] > col) {
                open_q = qpos[k];
                close_q = qpos[k + 1];
                break;
            }
        }
    }
    if (open_q < 0) return res;

    res.valid = true;
    if (!inner) {
        res.inclusive = true;
        res.start = { row, open_q };
        res.end = { row, close_q };
        return res;
    }

    if (open_q + 1 == close_q) {
        res.empty_spot = true;
        res.start = { row, close_q };
        res.end = { row, close_q };
        return res;
    }

    res.inclusive = true;
    res.start = { row, open_q + 1 };
    res.end = { row, utf8_prev_idx(ln, close_q) };
    return res;
}

static bool scan_forward_close(
    const std::vector<std::string>& lines,
    cursor_pos_t open_pos,
    char open_ch,
    char close_ch,
    cursor_pos_t& out_close
) {
    int depth = 1;
    int r = open_pos.row;
    int c = open_pos.col + 1;
    int scanned = 0;
    while (r < (int)lines.size() && scanned < 2000) {
        const std::string& ln = lines[r];
        while (c < (int)ln.size()) {
            char ch = ln[c];
            if ((ch == '"' || ch == '\'') && open_ch != ch) {
                char q = ch;
                c++;
                while (c < (int)ln.size()) {
                    if (ln[c] == '\\' && c + 1 < (int)ln.size()) c += 2;
                    else if (ln[c] == q) { c++; break; }
                    else c++;
                }
                continue;
            }
            if (ch == open_ch) depth++;
            else if (ch == close_ch) {
                depth--;
                if (depth == 0) {
                    out_close = { r, c };
                    return true;
                }
            }
            c++;
        }
        r++;
        c = 0;
        scanned++;
    }
    return false;
}

static bool scan_backward_open(
    const std::vector<std::string>& lines,
    cursor_pos_t from_pos,
    char open_ch,
    char close_ch,
    bool start_is_close,
    cursor_pos_t& out_open
) {
    int depth = 1;
    int r = from_pos.row;
    int c = start_is_close ? (from_pos.col - 1) : from_pos.col;
    int scanned = 0;

    while (r >= 0 && scanned < 2000) {
        const std::string& ln = lines[r];
        if (r != from_pos.row) {
            c = (int)ln.size() - 1;
        }
        while (c >= 0) {
            char ch = ln[c];
            if (ch == close_ch && !(r == from_pos.row && c == from_pos.col && !start_is_close)) {
                depth++;
            } else if (ch == open_ch) {
                depth--;
                if (depth == 0) {
                    out_open = { r, c };
                    return true;
                }
            }
            c--;
        }
        r--;
        scanned++;
    }
    return false;
}

static text_object_range_t resolve_bracket_object(
    const std::vector<std::string>& lines,
    int row,
    int col,
    bool inner,
    char open_ch,
    char close_ch
) {
    text_object_range_t res = {};
    if (row < 0 || row >= (int)lines.size()) return res;
    const std::string& cur_ln = lines[row];

    cursor_pos_t open_pos = { -1, -1 };
    cursor_pos_t close_pos = { -1, -1 };

    if (col >= 0 && col < (int)cur_ln.size() && cur_ln[col] == open_ch) {
        open_pos = { row, col };
        if (!scan_forward_close(lines, open_pos, open_ch, close_ch, close_pos)) return res;
    } else if (col >= 0 && col < (int)cur_ln.size() && cur_ln[col] == close_ch) {
        close_pos = { row, col };
        if (!scan_backward_open(lines, close_pos, open_ch, close_ch, true, open_pos)) return res;
    } else {
        int start_c = std::min(col, std::max(0, (int)cur_ln.size() - 1));
        if (scan_backward_open(lines, { row, start_c }, open_ch, close_ch, false, open_pos)) {
            if (!scan_forward_close(lines, open_pos, open_ch, close_ch, close_pos)) return res;
        } else {
            // Fallback: look forward on current line for next `open_ch`
            for (int c = std::max(0, col); c < (int)cur_ln.size(); c++) {
                if (cur_ln[c] == open_ch) {
                    open_pos = { row, c };
                    if (!scan_forward_close(lines, open_pos, open_ch, close_ch, close_pos)) return res;
                    break;
                }
            }
            if (open_pos.row < 0) return res;
        }
    }

    res.valid = true;
    if (!inner) {
        res.inclusive = true;
        res.start = open_pos;
        res.end = close_pos;
        return res;
    }

    // Empty single-line brackets `()`
    if (open_pos.row == close_pos.row && open_pos.col + 1 == close_pos.col) {
        res.empty_spot = true;
        res.start = close_pos;
        res.end = close_pos;
        return res;
    }

    // Multi-line block where `{` ends its line and `}` starts its line
    if (open_pos.row < close_pos.row) {
        const std::string& o_ln = lines[open_pos.row];
        const std::string& c_ln = lines[close_pos.row];
        bool open_at_eol = is_only_ws(o_ln.substr((size_t)(open_pos.col + 1)));
        bool close_at_bol = is_only_ws(c_ln.substr(0, (size_t)close_pos.col));

        if (open_at_eol && close_at_bol) {
            if (close_pos.row == open_pos.row + 1) {
                res.empty_block_lines = true;
                res.start = open_pos;
                res.end = close_pos;
                return res;
            }
            res.linewise = true;
            res.inclusive = true;
            res.start = { open_pos.row + 1, 0 };
            res.end = { close_pos.row - 1, 0 };
            return res;
        }
    }

    // Character-wise inner span
    cursor_pos_t inner_start = open_pos;
    if (open_pos.col + 1 < (int)lines[open_pos.row].size()) {
        inner_start.col = open_pos.col + 1;
    } else {
        inner_start.row = open_pos.row + 1;
        inner_start.col = 0;
    }

    cursor_pos_t inner_end = close_pos;
    if (close_pos.col > 0) {
        inner_end.col = utf8_prev_idx(lines[close_pos.row], close_pos.col);
    } else {
        inner_end.row = close_pos.row - 1;
        inner_end.col = utf8_last_char_idx(lines[inner_end.row]);
    }

    res.inclusive = true;
    res.start = inner_start;
    res.end = inner_end;
    return res;
}

text_object_range_t compute_text_object(
    const std::vector<std::string>& lines,
    int row,
    int col,
    bool inner,
    char obj_key
) {
    text_object_range_t empty = {};
    if (lines.empty() || row < 0 || row >= (int)lines.size()) return empty;

    switch (obj_key) {
    case 'w': return resolve_word_object(lines, row, col, inner, false);
    case 'W': return resolve_word_object(lines, row, col, inner, true);
    case '"':
    case '\'':
    case '`': return resolve_quote_object(lines, row, col, inner, obj_key);
    case '(':
    case ')':
    case 'b': return resolve_bracket_object(lines, row, col, inner, '(', ')');
    case '[':
    case ']': return resolve_bracket_object(lines, row, col, inner, '[', ']');
    case '{':
    case '}':
    case 'B': return resolve_bracket_object(lines, row, col, inner, '{', '}');
    case '<':
    case '>': return resolve_bracket_object(lines, row, col, inner, '<', '>');
    default:  return empty;
    }
}

void toggle_line_comments(editor_t& editor, int start_row, int end_row) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int nlines = (int)lines.size();
    if (nlines == 0) return;

    if (start_row > end_row) std::swap(start_row, end_row);
    start_row = std::max(0, start_row);
    end_row = std::min(nlines - 1, end_row);

    const char* prefix = "//";
    if (editor.viewport.filetype == FT_PYTHON || editor.viewport.filetype == FT_SCRIPT) {
        prefix = "#";
    }
    size_t plen = strlen(prefix);

    bool any_non_blank = false;
    bool all_commented = true;
    int min_indent = INT_MAX;

    for (int r = start_row; r <= end_row; r++) {
        if (is_only_ws(lines[r])) continue;
        any_non_blank = true;
        int ind = lead_ws_col(lines[r]);
        if (ind < min_indent) min_indent = ind;
        if (lines[r].compare((size_t)ind, plen, prefix) != 0) {
            all_commented = false;
        }
    }

    editor_save_undo(editor);

    if (!any_non_blank) {
        // Comment single blank line at column 0
        lines[start_row].insert(0, std::string(prefix) + " ");
    } else if (all_commented) {
        for (int r = start_row; r <= end_row; r++) {
            if (is_only_ws(lines[r])) continue;
            int ind = lead_ws_col(lines[r]);
            if (lines[r].compare((size_t)ind, plen, prefix) == 0) {
                size_t rem = plen;
                if ((size_t)ind + plen < lines[r].size() && lines[r][(size_t)ind + plen] == ' ') {
                    rem += 1;
                }
                lines[r].erase((size_t)ind, rem);
            }
        }
    } else {
        std::string ins = std::string(prefix) + " ";
        for (int r = start_row; r <= end_row; r++) {
            if (is_only_ws(lines[r])) continue;
            int pos = std::min(min_indent, (int)lines[r].size());
            lines[r].insert((size_t)pos, ins);
        }
    }

    editor.viewport.buffer.modified = true;
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);
}

