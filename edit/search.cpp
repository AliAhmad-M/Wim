#include "search.hpp"
#include "textobj.hpp"
#include "../common/clipboard.hpp"
#include "../common/utf8.hpp"

#include <algorithm>
#include <ctype.h>
#include <stdio.h>

static int lead_non_blank(const std::string& s) {
    int i = 0;
    while (i < (int)s.size() && (s[i] == ' ' || s[i] == '\t')) i++;
    return i;
}

static void split_lines_lf(const std::string& text, std::vector<std::string>& out) {
    out.clear();
    size_t pos = 0;
    while (true) {
        size_t nl = text.find('\n', pos);
        if (nl == std::string::npos) {
            out.push_back(text.substr(pos));
            break;
        }
        out.push_back(text.substr(pos, nl - pos));
        pos = nl + 1;
    }
}

void yank_text_range(
    editor_t& editor,
    cursor_pos_t a,
    cursor_pos_t b,
    bool linewise,
    bool inclusive
) {
    const std::vector<std::string>& lines = editor.viewport.buffer.lines;
    if (lines.empty()) return;

    if (a.row > b.row || (a.row == b.row && a.col > b.col)) {
        std::swap(a, b);
    }

    a.row = std::max(0, std::min((int)lines.size() - 1, a.row));
    b.row = std::max(0, std::min((int)lines.size() - 1, b.row));

    std::string yanked;
    if (linewise) {
        for (int r = a.row; r <= b.row; r++) {
            yanked += lines[r];
            if (r < b.row) yanked += '\n';
        }
        clipboard_set(yanked, true, editor.config.sync_clipboard);
        int cnt = b.row - a.row + 1;
        if (cnt > 1) {
            editor_set_status(editor, std::to_string(cnt) + " lines yanked");
        }
        return;
    }

    a.col = utf8_snap_left(lines[a.row], std::max(0, std::min((int)lines[a.row].size(), a.col)));
    int end_col = inclusive ? utf8_next_idx(lines[b.row], b.col) : utf8_snap_left(lines[b.row], b.col);
    end_col = std::max(0, std::min((int)lines[b.row].size(), end_col));

    if (a.row == b.row) {
        if (end_col > a.col) {
            yanked = lines[a.row].substr((size_t)a.col, (size_t)(end_col - a.col));
        }
    } else {
        yanked = lines[a.row].substr((size_t)a.col) + "\n";
        for (int r = a.row + 1; r < b.row; r++) {
            yanked += lines[r] + "\n";
        }
        yanked += lines[b.row].substr(0, (size_t)end_col);
    }

    clipboard_set(yanked, false, editor.config.sync_clipboard);
    int span_rows = b.row - a.row + 1;
    if (span_rows > 1) {
        editor_set_status(editor, std::to_string(span_rows) + " lines yanked");
    }
}

void paste_from_clipboard(editor_t& editor, bool paste_after, int count) {
    if (count < 1) count = 1;
    clipboard_data_t clip = clipboard_get(editor.config.sync_clipboard);
    if (clip.text.empty() && !clip.is_linewise) {
        editor_set_status(editor, "Clipboard is empty", false);
        return;
    }

    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    if (lines.empty()) lines.push_back("");

    editor_save_undo(editor);

    if (clip.is_linewise && editor.mode != INSERT) {
        std::vector<std::string> chunk;
        split_lines_lf(clip.text, chunk);

        int insert_row = paste_after ? (editor.viewport.cursor_row + 1) : editor.viewport.cursor_row;
        insert_row = std::max(0, std::min((int)lines.size(), insert_row));

        std::vector<std::string> total_insert;
        total_insert.reserve(chunk.size() * (size_t)count);
        for (int c = 0; c < count; c++) {
            total_insert.insert(total_insert.end(), chunk.begin(), chunk.end());
        }

        lines.insert(lines.begin() + insert_row, total_insert.begin(), total_insert.end());
        editor.viewport.cursor_row = insert_row;
        editor.viewport.cursor_col = lead_non_blank(lines[insert_row]);
        editor.viewport.buffer.modified = true;
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
        return;
    }

    // Stream / character-wise paste
    std::string payload;
    for (int c = 0; c < count; c++) {
        payload += clip.text;
    }

    std::vector<std::string> parts;
    split_lines_lf(payload, parts);
    if (parts.empty()) return;

    int row = editor.viewport.cursor_row;
    int line_len = (int)lines[row].size();
    int ins_col = editor.viewport.cursor_col;

    if (editor.mode != INSERT && paste_after && line_len > 0) {
        ins_col = std::min(line_len, ins_col + 1);
    } else {
        ins_col = std::max(0, std::min(line_len, ins_col));
    }

    if (parts.size() == 1) {
        lines[row].insert((size_t)ins_col, parts[0]);
        if (editor.mode == INSERT) {
            editor.viewport.cursor_col = ins_col + (int)parts[0].size();
        } else {
            editor.viewport.cursor_col = ins_col + std::max(0, (int)parts[0].size() - 1);
        }
    } else {
        std::string prefix = lines[row].substr(0, (size_t)ins_col);
        std::string suffix = lines[row].substr((size_t)ins_col);

        lines[row] = prefix + parts[0];
        std::vector<std::string> mid_and_end;
        mid_and_end.reserve(parts.size() - 1);
        for (size_t i = 1; i + 1 < parts.size(); i++) {
            mid_and_end.push_back(parts[i]);
        }
        mid_and_end.push_back(parts.back() + suffix);

        lines.insert(lines.begin() + row + 1, mid_and_end.begin(), mid_and_end.end());
        editor.viewport.cursor_row = row + (int)parts.size() - 1;
        if (editor.mode == INSERT) {
            editor.viewport.cursor_col = (int)parts.back().size();
        } else {
            editor.viewport.cursor_col = std::max(0, (int)parts.back().size() - 1);
        }
    }

    editor.viewport.buffer.modified = true;
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);
}

bool handle_visual_action(editor_t& editor, int key) {
    bool linewise = (editor.mode == VISUAL_LINE);
    cursor_pos_t a = { editor.sel_anchor_row, editor.sel_anchor_col };
    cursor_pos_t b = { editor.viewport.cursor_row, editor.viewport.cursor_col };

    switch (key) {
    case 'v':
        if (editor.mode == VISUAL) {
            editor.mode = NORMAL;
        } else {
            editor.mode = VISUAL;
        }
        return true;

    case 'V':
        if (editor.mode == VISUAL_LINE) {
            editor.mode = NORMAL;
        } else {
            editor.mode = VISUAL_LINE;
        }
        return true;

    case 'o':
    case 'O':
        std::swap(editor.sel_anchor_row, editor.viewport.cursor_row);
        std::swap(editor.sel_anchor_col, editor.viewport.cursor_col);
        editor_update_preferred_col(editor);
        return true;

    case 'y':
    case 'Y': {
        yank_text_range(editor, a, b, linewise || key == 'Y', true);
        cursor_pos_t top = (a.row < b.row || (a.row == b.row && a.col <= b.col)) ? a : b;
        editor.mode = NORMAL;
        editor.viewport.cursor_row = top.row;
        editor.viewport.cursor_col = linewise ? lead_non_blank(editor.viewport.buffer.lines[top.row]) : top.col;
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
        return true;
    }

    case 'd':
    case 'D':
    case 'x':
    case 'X':
        editor_save_undo(editor);
        editor.mode = NORMAL;
        delete_text_range(editor, a, b, linewise || key == 'D' || key == 'X', true, true);
        return true;

    case 'c':
    case 'C':
    case 's':
    case 'S': {
        editor_save_undo(editor);
        bool lw = linewise || key == 'C' || key == 'S';
        if (lw) {
            int r1 = std::min(a.row, b.row);
            int r2 = std::max(a.row, b.row);
            std::string indent;
            const std::string& first = editor.viewport.buffer.lines[r1];
            int nb = lead_non_blank(first);
            if (editor.config.auto_indent && nb > 0) {
                indent = first.substr(0, (size_t)nb);
            }
            yank_text_range(editor, a, b, true, true);
            editor.viewport.buffer.lines.erase(
                editor.viewport.buffer.lines.begin() + r1,
                editor.viewport.buffer.lines.begin() + r2 + 1
            );
            editor.viewport.buffer.lines.insert(editor.viewport.buffer.lines.begin() + r1, indent);
            editor.viewport.cursor_row = r1;
            editor.viewport.cursor_col = (int)indent.size();
            editor.viewport.buffer.modified = true;
            editor.mode = INSERT;
        } else {
            delete_text_range(editor, a, b, false, true, true);
            editor.mode = INSERT;
        }
        editor_update_preferred_col(editor);
        return true;
    }

    case '>':
    case '<':
        editor.mode = NORMAL;
        indent_lines(editor, a.row, b.row, key == '>');
        return true;

    case 'J': {
        int r1 = std::min(a.row, b.row);
        int r2 = std::max(a.row, b.row);
        editor.mode = NORMAL;
        editor.viewport.cursor_row = r1;
        join_lines_at_cursor(editor, std::max(2, r2 - r1 + 1));
        return true;
    }

    case '~': {
        editor_save_undo(editor);
        if (a.row > b.row || (a.row == b.row && a.col > b.col)) std::swap(a, b);
        for (int r = a.row; r <= b.row; r++) {
            std::string& ln = editor.viewport.buffer.lines[r];
            int c1 = (linewise || r > a.row) ? 0 : a.col;
            int c2 = (linewise || r < b.row) ? ((int)ln.size() - 1) : std::min((int)ln.size() - 1, b.col);
            for (int c = c1; c <= c2; c++) {
                unsigned char ch = (unsigned char)ln[c];
                if (isupper(ch)) ln[c] = (char)tolower(ch);
                else if (islower(ch)) ln[c] = (char)toupper(ch);
            }
        }
        editor.viewport.buffer.modified = true;
        editor.mode = NORMAL;
        editor.viewport.cursor_row = a.row;
        editor.viewport.cursor_col = a.col;
        editor_clamp_cursor(editor);
        return true;
    }

    case 'p':
    case 'P': {
        clipboard_data_t existing = clipboard_get(editor.config.sync_clipboard);
        editor_save_undo(editor);
        editor.mode = NORMAL;
        delete_text_range(editor, a, b, linewise, true, false);
        clipboard_set(existing.text, existing.is_linewise, editor.config.sync_clipboard);
        paste_from_clipboard(editor, false, 1);
        return true;
    }

    default:
        return false;
    }
}

static size_t find_substr_opt_case(const std::string& hay, const std::string& needle, size_t start_pos, bool ignore_case) {
    if (needle.empty() || start_pos > hay.size() || needle.size() > hay.size() - start_pos) {
        return std::string::npos;
    }
    if (!ignore_case) {
        return hay.find(needle, start_pos);
    }
    for (size_t i = start_pos; i + needle.size() <= hay.size(); i++) {
        bool ok = true;
        for (size_t k = 0; k < needle.size(); k++) {
            if (tolower((unsigned char)hay[i + k]) != tolower((unsigned char)needle[k])) {
                ok = false;
                break;
            }
        }
        if (ok) return i;
    }
    return std::string::npos;
}

static size_t rfind_substr_opt_case(const std::string& hay, const std::string& needle, size_t max_start, bool ignore_case) {
    if (needle.empty() || hay.size() < needle.size()) {
        return std::string::npos;
    }
    size_t limit = std::min(max_start, hay.size() - needle.size());
    if (!ignore_case) {
        return hay.rfind(needle, limit);
    }
    for (size_t idx = limit + 1; idx > 0; idx--) {
        size_t i = idx - 1;
        bool ok = true;
        for (size_t k = 0; k < needle.size(); k++) {
            if (tolower((unsigned char)hay[i + k]) != tolower((unsigned char)needle[k])) {
                ok = false;
                break;
            }
        }
        if (ok) return i;
    }
    return std::string::npos;
}

bool editor_find_match(editor_t& editor, bool forward, bool include_current) {
    if (editor.search_query.empty()) {
        editor_set_status(editor, "No previous regular expression", true);
        return false;
    }

    const std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int nlines = (int)lines.size();
    if (nlines == 0) return false;

    int start_r = editor.viewport.cursor_row;
    int start_c = editor.viewport.cursor_col;
    bool ic = editor.config.ignore_case;

    if (forward) {
        // Current line after cursor
        size_t c0 = (size_t)(include_current ? start_c : (start_c + 1));
        size_t hit = find_substr_opt_case(lines[start_r], editor.search_query, c0, ic);
        if (hit != std::string::npos) {
            editor.viewport.cursor_row = start_r;
            editor.viewport.cursor_col = (int)hit;
            editor_update_preferred_col(editor);
            return true;
        }

        for (int offset = 1; offset <= nlines; offset++) {
            int r = (start_r + offset) % nlines;
            hit = find_substr_opt_case(lines[r], editor.search_query, 0, ic);
            if (hit != std::string::npos) {
                if (start_r + offset >= nlines) {
                    editor_set_status(editor, "search hit BOTTOM, continuing at TOP", false);
                }
                editor.viewport.cursor_row = r;
                editor.viewport.cursor_col = (int)hit;
                editor_update_preferred_col(editor);
                return true;
            }
        }
    } else {
        // Current line before cursor
        int c0 = include_current ? start_c : (start_c - 1);
        if (c0 >= 0) {
            size_t hit = rfind_substr_opt_case(lines[start_r], editor.search_query, (size_t)c0, ic);
            if (hit != std::string::npos) {
                editor.viewport.cursor_row = start_r;
                editor.viewport.cursor_col = (int)hit;
                editor_update_preferred_col(editor);
                return true;
            }
        }

        for (int offset = 1; offset <= nlines; offset++) {
            int r = (start_r - offset + nlines) % nlines;
            if (!lines[r].empty()) {
                size_t hit = rfind_substr_opt_case(lines[r], editor.search_query, lines[r].size(), ic);
                if (hit != std::string::npos) {
                    if (start_r - offset < 0) {
                        editor_set_status(editor, "search hit TOP, continuing at BOTTOM", false);
                    }
                    editor.viewport.cursor_row = r;
                    editor.viewport.cursor_col = (int)hit;
                    editor_update_preferred_col(editor);
                    return true;
                }
            }
        }
    }

    editor_set_status(editor, "Pattern not found: " + editor.search_query, true);
    return false;
}

static bool parse_sub_part(const std::string& expr, size_t& i, char delim, std::string& out) {
    out.clear();
    while (i < expr.size()) {
        if (expr[i] == '\\' && i + 1 < expr.size()) {
            char nxt = expr[i + 1];
            if (nxt == delim || nxt == '\\') {
                out += nxt;
            } else if (nxt == 't') {
                out += '\t';
            } else {
                out += '\\';
                out += nxt;
            }
            i += 2;
            continue;
        }
        if (expr[i] == delim) {
            i++;
            return true;
        }
        out += expr[i++];
    }
    return false;
}

bool editor_execute_substitute(editor_t& editor, const std::string& expr, int start_row, int end_row) {
    if (expr.size() < 2) {
        editor_set_status(editor, "Invalid substitute command", true);
        return false;
    }

    char delim = expr[0];
    if (isalnum((unsigned char)delim)) {
        editor_set_status(editor, "Invalid substitute delimiter", true);
        return false;
    }

    size_t idx = 1;
    std::string pattern;
    std::string replacement;
    if (!parse_sub_part(expr, idx, delim, pattern)) {
        editor_set_status(editor, "Missing substitute delimiter", true);
        return false;
    }
    // Replacement may omit trailing delimiter (e.g. `:s/foo/bar`)
    parse_sub_part(expr, idx, delim, replacement);

    bool global_flag = false;
    bool ignore_case = editor.config.ignore_case;
    while (idx < expr.size()) {
        if (expr[idx] == 'g') global_flag = true;
        else if (expr[idx] == 'i') ignore_case = true;
        else if (expr[idx] == 'I') ignore_case = false;
        idx++;
    }

    if (pattern.empty()) {
        pattern = editor.search_query;
    }
    if (pattern.empty()) {
        editor_set_status(editor, "Empty substitute pattern", true);
        return false;
    }

    editor.search_query = pattern;

    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    int nlines = (int)lines.size();
    start_row = std::max(0, std::min(nlines - 1, start_row));
    end_row = std::max(0, std::min(nlines - 1, end_row));
    if (start_row > end_row) std::swap(start_row, end_row);

    bool undo_pushed = false;
    int total_subs = 0;
    int affected_lines = 0;

    for (int r = start_row; r <= end_row; r++) {
        std::string& ln = lines[r];
        size_t pos = 0;
        bool line_changed = false;

        while (pos <= ln.size()) {
            size_t hit = find_substr_opt_case(ln, pattern, pos, ignore_case);
            if (hit == std::string::npos) break;

            if (!undo_pushed) {
                editor_save_undo(editor);
                undo_pushed = true;
            }

            ln.replace(hit, pattern.size(), replacement);
            pos = hit + replacement.size();
            total_subs++;
            line_changed = true;

            if (!global_flag) break;
        }

        if (line_changed) {
            affected_lines++;
            editor.viewport.cursor_row = r;
        }
    }

    if (total_subs == 0) {
        editor_set_status(editor, "Pattern not found: " + pattern, true);
        return false;
    }

    editor.viewport.buffer.modified = true;
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);

    char msg[96];
    snprintf(msg, sizeof(msg), "%d substitution%s on %d line%s",
        total_subs, total_subs == 1 ? "" : "s",
        affected_lines, affected_lines == 1 ? "" : "s"
    );
    editor_set_status(editor, msg, false);
    return true;
}

