#include "viewport.hpp"

#include <algorithm>
#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "../common/color.hpp"
#include "../common/utf8.hpp"

// Mode constants matching editor_mode_t
#define VIEW_MODE_NORMAL      0
#define VIEW_MODE_INSERT      1
#define VIEW_MODE_COMMAND     2
#define VIEW_MODE_VISUAL      3
#define VIEW_MODE_VISUAL_LINE 4
#define VIEW_MODE_SEARCH_FWD  5
#define VIEW_MODE_SEARCH_BWD  6
#define VIEW_MODE_FINDER      7

#define VIEW_SPLIT_NONE       0
#define VIEW_SPLIT_VERTICAL   1
#define VIEW_SPLIT_HORIZONTAL 2

int byte_col_to_visual_col(const std::string& line, int byte_col, int tab_size) {
    if (tab_size <= 0) tab_size = 4;
    int vcol = 0;
    int limit = (int)line.size();
    int end = (byte_col < limit) ? byte_col : limit;

    int i = 0;
    while (i < end) {
        if (line[i] == '\t') {
            vcol += tab_size - (vcol % tab_size);
            i++;
        } else {
            int seq = 1;
            uint32_t cp = utf8_decode_at(line, i, seq);
            vcol += utf8_cp_width(cp);
            i += (seq > 0) ? seq : 1;
        }
    }
    if (byte_col > limit) {
        vcol += (byte_col - limit);
    }
    return vcol;
}

int visual_col_to_byte_col(const std::string& line, int target_vcol, int tab_size) {
    if (target_vcol <= 0 || line.empty()) return 0;
    if (tab_size <= 0) tab_size = 4;

    int vcol = 0;
    int len = (int)line.size();
    int i = 0;
    while (i < len) {
        int seq = 1;
        int w = 1;
        if (line[i] == '\t') {
            w = tab_size - (vcol % tab_size);
        } else {
            uint32_t cp = utf8_decode_at(line, i, seq);
            if (seq < 1) seq = 1;
            w = utf8_cp_width(cp);
        }
        if (vcol + w > target_vcol) {
            return i;
        }
        vcol += w;
        i += seq;
    }
    return len;
}

void refresh_viewport_dimensions(viewport_t& viewport) {
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    if (GetConsoleScreenBufferInfo(h_out, &csbi)) {
        int w = csbi.srWindow.Right - csbi.srWindow.Left + 1;
        int h = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;
        if (w > 12) viewport.width = w;
        if (h > 5) viewport.height = h;
    }
}

static void save_console_state(viewport_t& viewport) {
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    viewport.original_state.buffer = nullptr;
    viewport.original_state.out_mode = 0;
    viewport.original_state.vt_enabled = false;

    DWORD mode = 0;
    if (GetConsoleMode(h_out, &mode)) {
        viewport.original_state.out_mode = mode;
        DWORD vt_mode = mode | ENABLE_VIRTUAL_TERMINAL_PROCESSING | ENABLE_PROCESSED_OUTPUT;
        if (SetConsoleMode(h_out, vt_mode)) {
            viewport.original_state.vt_enabled = true;
            const char* enter_alt = VT_ALT_SCREEN_ON VT_CLEAR_SCREEN VT_HOME;
            DWORD written = 0;
            WriteFile(h_out, enter_alt, (DWORD)strlen(enter_alt), &written, NULL);
            return;
        }
    }

    CONSOLE_SCREEN_BUFFER_INFO csbi;
    if (!GetConsoleScreenBufferInfo(h_out, &csbi)) {
        return;
    }

    viewport.original_state.cursor_pos = csbi.dwCursorPosition;
    viewport.original_state.window = csbi.srWindow;
    viewport.original_state.buffer_size = csbi.dwSize;

    DWORD total = (DWORD)csbi.dwSize.X * (DWORD)csbi.dwSize.Y;
    viewport.original_state.buffer = new CHAR_INFO[total];

    COORD origin = { 0, 0 };
    SMALL_RECT region = {
        0, 0,
        (SHORT)(csbi.dwSize.X - 1),
        (SHORT)(csbi.dwSize.Y - 1)
    };

    if (!ReadConsoleOutputW(h_out, viewport.original_state.buffer, csbi.dwSize, origin, &region)) {
        delete[] viewport.original_state.buffer;
        viewport.original_state.buffer = nullptr;
    }
}

static void restore_console_state(const viewport_t& viewport) {
    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);

    if (viewport.original_state.vt_enabled) {
        const char* exit_alt = CRESET VT_CURSOR_DEFAULT VT_SHOW_CURSOR VT_ALT_SCREEN_OFF;
        DWORD written = 0;
        WriteFile(h_out, exit_alt, (DWORD)strlen(exit_alt), &written, NULL);
        SetConsoleMode(h_out, viewport.original_state.out_mode);
        return;
    }

    if (viewport.original_state.buffer != nullptr) {
        COORD origin = { 0, 0 };
        SMALL_RECT region = {
            0, 0,
            (SHORT)(viewport.original_state.buffer_size.X - 1),
            (SHORT)(viewport.original_state.buffer_size.Y - 1)
        };
        WriteConsoleOutputW(h_out, viewport.original_state.buffer,
            viewport.original_state.buffer_size, origin, &region);
        SetConsoleCursorPosition(h_out, viewport.original_state.cursor_pos);
    }
}

viewport_t init_viewport(const file_buffer_t& buffer) {
    viewport_t viewport;
    viewport.width = 80;
    viewport.height = 24;
    viewport.text_start_row = 0;
    viewport.content_height = 22;
    viewport.gutter_width = 6;
    viewport.rendered_pane_count = 1;
    viewport.active_pane_slot = 0;
    memset(viewport.pane_rects, 0, sizeof(viewport.pane_rects));
    viewport.cursor_row = 0;
    viewport.cursor_col = 0;
    viewport.preferred_col = 0;
    viewport.scroll_offset = 0;
    viewport.col_offset = 0;
    viewport.buffer = buffer;
    viewport.filetype = detect_filetype(buffer.name);
    viewport.is_binary_view = false;
    viewport.original_state.buffer = nullptr;
    viewport.original_state.buffer_size = { 0, 0 };
    viewport.original_state.out_mode = 0;
    viewport.original_state.vt_enabled = false;

    save_console_state(viewport);
    refresh_viewport_dimensions(viewport);
    return viewport;
}

static bool is_byte_selected_in_pane(
    int cursor_row,
    int cursor_col,
    const render_context_t& ctx,
    int row,
    int col,
    int line_len
) {
    if (!ctx.has_selection) return false;

    int r1 = ctx.sel_start_row, c1 = ctx.sel_start_col;
    int r2 = cursor_row, c2 = cursor_col;

    if (r1 > r2 || (r1 == r2 && c1 > c2)) {
        std::swap(r1, r2);
        std::swap(c1, c2);
    }

    if (row < r1 || row > r2) return false;
    if (ctx.selection_linewise) return true;

    if (r1 == r2) {
        return col >= c1 && col <= c2;
    }
    if (row == r1) return col >= c1;
    if (row == r2) return (line_len == 0) ? true : (col <= c2);
    return true;
}

static void find_line_search_matches(const std::string& line, const std::string& query, bool ignore_case, std::vector<uint8_t>& match_mask) {
    match_mask.assign(line.size(), 0);
    if (query.empty() || line.empty() || query.size() > line.size()) return;

    if (!ignore_case) {
        size_t pos = 0;
        while ((pos = line.find(query, pos)) != std::string::npos) {
            for (size_t k = 0; k < query.size(); k++) match_mask[pos + k] = 1;
            pos += query.size();
        }
    } else {
        std::string l_line = line;
        std::string l_query = query;
        for (size_t i = 0; i < l_line.size(); i++) l_line[i] = (char)tolower((unsigned char)l_line[i]);
        for (size_t i = 0; i < l_query.size(); i++) l_query[i] = (char)tolower((unsigned char)l_query[i]);

        size_t pos = 0;
        while ((pos = l_line.find(l_query, pos)) != std::string::npos) {
            for (size_t k = 0; k < l_query.size(); k++) match_mask[pos + k] = 1;
            pos += l_query.size();
        }
    }
}

typedef struct {
    const file_buffer_t* buffer;
    filetype_t filetype;
    int cursor_row;
    int cursor_col;
    int scroll_offset;
    int col_offset;
    bool is_binary_view;
    bool is_focused;
} pane_draw_input_t;

static void clamp_and_scroll_pane(
    pane_draw_input_t& p,
    int content_rows,
    int pane_width,
    const editor_config_t& cfg,
    int& out_gutter_width,
    int& out_max_digits
) {
    int total_lines = (int)p.buffer->lines.size();
    if (total_lines < 1) total_lines = 1;

    out_max_digits = (int)std::to_string(total_lines).size();
    if (out_max_digits < 3) out_max_digits = 3;
    out_gutter_width = cfg.line_numbers ? (out_max_digits + 3) : 1;
    if (out_gutter_width > pane_width - 4) {
        out_gutter_width = std::max(0, pane_width - 4);
    }

    int text_w = std::max(2, pane_width - out_gutter_width);

    if (p.cursor_row < 0) p.cursor_row = 0;
    if (p.cursor_row >= (int)p.buffer->lines.size()) {
        p.cursor_row = std::max(0, (int)p.buffer->lines.size() - 1);
    }
    int cur_len = p.buffer->lines.empty() ? 0 : (int)p.buffer->lines[p.cursor_row].size();
    if (p.cursor_col < 0) p.cursor_col = 0;
    if (p.cursor_col > cur_len) p.cursor_col = cur_len;

    if (!p.is_binary_view) {
        if (p.cursor_row >= p.scroll_offset + content_rows) {
            p.scroll_offset = p.cursor_row - content_rows + 1;
        }
        if (p.cursor_row < p.scroll_offset) {
            p.scroll_offset = p.cursor_row;
        }
        if (p.scroll_offset < 0) p.scroll_offset = 0;

        if (!p.buffer->lines.empty()) {
            int cur_vcol = byte_col_to_visual_col(p.buffer->lines[p.cursor_row], p.cursor_col, cfg.tab_size);
            if (cur_vcol >= p.col_offset + text_w) {
                p.col_offset = cur_vcol - text_w + 1;
            }
            if (cur_vcol < p.col_offset) {
                p.col_offset = cur_vcol;
            }
        }
        if (p.col_offset < 0) p.col_offset = 0;
    } else {
        if (p.scroll_offset < 0) p.scroll_offset = 0;
    }
}

// Render `pane_height` rows (content_rows + 1 status bar row), each padded to exact `pane_width` cells!
static void render_single_pane_box(
    pane_draw_input_t& p,
    int pane_width,
    int pane_height,
    const editor_config_t& cfg,
    const render_context_t& ctx,
    int& out_gutter_width,
    std::vector<std::string>& out_rows
) {
    out_rows.clear();
    if (pane_height < 2) pane_height = 2;
    if (pane_width < 6) pane_width = 6;

    int content_rows = pane_height - 1;
    int max_digits = 3;
    clamp_and_scroll_pane(p, content_rows, pane_width, cfg, out_gutter_width, max_digits);

    int text_width = std::max(1, pane_width - out_gutter_width);

    if (p.is_binary_view) {
        std::string data;
        const char* eol_str = (p.buffer->eol == EOL_CRLF) ? "\r\n" : "\n";
        for (size_t i = 0; i < p.buffer->lines.size(); i++) {
            data += p.buffer->lines[i];
            if (i + 1 < p.buffer->lines.size()) data += eol_str;
        }

        int bytes_per_line = (pane_width - 14) / 4;
        if (bytes_per_line >= 16) bytes_per_line = 16;
        else if (bytes_per_line >= 8) bytes_per_line = 8;
        else if (bytes_per_line < 4) bytes_per_line = 4;

        int total_bytes = (int)data.size();
        int max_scroll = (total_bytes > 0) ? (total_bytes / bytes_per_line) : 0;
        if (p.scroll_offset > max_scroll) p.scroll_offset = max_scroll;
        int start_byte = p.scroll_offset * bytes_per_line;

        char buf[64];
        for (int row = 0; row < content_rows; row++) {
            std::string rstr;
            int vis_used = 0;
            int offset = start_byte + row * bytes_per_line;

            if (offset >= total_bytes && !(total_bytes == 0 && row == 0)) {
                rstr += BLU "~" CRESET;
                vis_used = 1;
            } else {
                if (pane_width >= 12) {
                    snprintf(buf, sizeof(buf), CYN "%08X: " CRESET, (unsigned int)offset);
                    rstr += buf;
                    vis_used += 10;
                }
                for (int b = 0; b < bytes_per_line && vis_used + 3 <= pane_width; b++) {
                    if (offset + b < total_bytes) {
                        unsigned char byte = (unsigned char)data[offset + b];
                        if (byte == 0) rstr += BBLK;
                        else if (byte >= 32 && byte <= 126) rstr += WHT;
                        else rstr += YEL;
                        snprintf(buf, sizeof(buf), "%02X ", byte);
                        rstr += buf;
                        rstr += CRESET;
                    } else {
                        rstr += "   ";
                    }
                    vis_used += 3;
                }
                if (vis_used + 3 + bytes_per_line <= pane_width) {
                    rstr += BBLK " | " CRESET;
                    vis_used += 3;
                    for (int b = 0; b < bytes_per_line && offset + b < total_bytes && vis_used < pane_width; b++) {
                        unsigned char byte = (unsigned char)data[offset + b];
                        if (byte >= 32 && byte <= 126) {
                            rstr += GRN;
                            rstr += (char)byte;
                        } else {
                            rstr += BBLK ".";
                        }
                        vis_used++;
                    }
                    rstr += CRESET;
                }
            }

            if (vis_used < pane_width) {
                rstr.append((size_t)(pane_width - vis_used), ' ');
            }
            out_rows.push_back(rstr);
        }
    } else {
        std::vector<uint8_t> ml_states;
        if (cfg.syntax_enabled) {
            compute_line_states(p.buffer->lines, p.filetype, ml_states);
        }

        int match_br_row = -1, match_br_col = -1;
        bool has_bracket_match = p.is_focused && find_matching_bracket(
            p.buffer->lines, p.cursor_row, p.cursor_col, match_br_row, match_br_col
        );

        std::vector<uint8_t> tokens;
        std::vector<uint8_t> search_mask;
        char gutter_buf[48];

        for (int i = 0; i < content_rows; i++) {
            std::string rstr;
            int line_idx = i + p.scroll_offset;

            if (line_idx < (int)p.buffer->lines.size()) {
                const std::string& line = p.buffer->lines[line_idx];
                bool is_cur_line = (p.is_focused && line_idx == p.cursor_row);
                int vis_used = 0;

                if (cfg.line_numbers && out_gutter_width >= max_digits + 3) {
                    int disp_num = line_idx + 1;
                    if (cfg.relative_numbers && !is_cur_line) {
                        disp_num = abs(line_idx - p.cursor_row);
                    }
                    if (is_cur_line) {
                        snprintf(gutter_buf, sizeof(gutter_buf), BYEL CBOLD "%*d " CRESET BBLK "| " CRESET, max_digits, disp_num);
                    } else {
                        snprintf(gutter_buf, sizeof(gutter_buf), BBLK "%*d | " CRESET, max_digits, disp_num);
                    }
                    rstr += gutter_buf;
                    vis_used = out_gutter_width;
                } else if (out_gutter_width > 0) {
                    rstr.append((size_t)out_gutter_width, ' ');
                    vis_used = out_gutter_width;
                }

                if (cfg.syntax_enabled) {
                    uint8_t st = (line_idx < (int)ml_states.size()) ? ml_states[line_idx] : ML_NORMAL;
                    tokenize_line(line, p.filetype, st, tokens);
                } else {
                    tokens.assign(line.size(), TOK_DEFAULT);
                }

                if (cfg.highlight_search && !ctx.search_query.empty()) {
                    find_line_search_matches(line, ctx.search_query, cfg.ignore_case, search_mask);
                } else {
                    search_mask.assign(line.size(), 0);
                }

                bool use_curline_bg = (cfg.cursor_line && is_cur_line && !(p.is_focused && ctx.has_selection));
                const char* line_bg = use_curline_bg ? BG_CURLINE : "";
                if (*line_bg) rstr += line_bg;

                int vcol = 0;
                int max_vcol = p.col_offset + text_width;
                int last_style_key = -1;

                if (line.empty() && p.is_focused && ctx.has_selection &&
                    is_byte_selected_in_pane(p.cursor_row, p.cursor_col, ctx, line_idx, 0, 0)) {
                    if (p.col_offset == 0 && vis_used < pane_width) {
                        rstr += BG_VISUAL " " CRESET;
                        if (*line_bg) rstr += line_bg;
                        vis_used++;
                    }
                }

                size_t b = 0;
                while (b < line.size()) {
                    int seq = 1;
                    int span = 1;
                    uint32_t cp = 0;

                    if (line[b] == '\t') {
                        span = cfg.tab_size - (vcol % cfg.tab_size);
                        cp = '\t';
                    } else {
                        cp = utf8_decode_at(line, (int)b, seq);
                        if (seq < 1) seq = 1;
                        span = utf8_cp_width(cp);
                    }

                    if (vcol + span <= p.col_offset) {
                        vcol += span;
                        b += (size_t)seq;
                        continue;
                    }
                    if (vcol >= max_vcol) {
                        break;
                    }

                    bool sel = p.is_focused && is_byte_selected_in_pane(
                        p.cursor_row, p.cursor_col, ctx, line_idx, (int)b, (int)line.size()
                    );
                    bool srch = (b < search_mask.size() && search_mask[b] != 0);
                    bool brk = has_bracket_match &&
                        ((line_idx == match_br_row && (int)b == match_br_col) ||
                         (line_idx == p.cursor_row && (int)b == p.cursor_col));
                    uint8_t tok = (b < tokens.size()) ? tokens[b] : TOK_DEFAULT;

                    int style_key = ((int)tok) | (sel ? 0x100 : 0) | (srch ? 0x200 : 0) | (brk ? 0x400 : 0);
                    if (style_key != last_style_key) {
                        rstr += CRESET;
                        if (srch) {
                            bool on_cursor = (p.is_focused && line_idx == p.cursor_row &&
                                              (int)b >= p.cursor_col &&
                                              (int)b < p.cursor_col + (int)ctx.search_query.size());
                            rstr += on_cursor ? BG_SEARCH_CUR : BG_SEARCH;
                        } else if (sel) {
                            rstr += BG_VISUAL;
                            rstr += token_ansi_color(tok);
                        } else if (brk) {
                            rstr += BG_BRACKET CBOLD;
                        } else {
                            if (*line_bg) rstr += line_bg;
                            rstr += token_ansi_color(tok);
                        }
                        last_style_key = style_key;
                    }

                    if (cp == '\t') {
                        for (int s = 0; s < span; s++) {
                            int cur_v = vcol + s;
                            if (cur_v >= p.col_offset && cur_v < max_vcol && vis_used < pane_width) {
                                rstr += ' ';
                                vis_used++;
                            }
                        }
                    } else if (span == 0) {
                        // Zero-width combining character attached to visible cell
                        if (vcol >= p.col_offset && vcol < max_vcol) {
                            rstr.append(line, b, (size_t)seq);
                        }
                    } else if (vcol >= p.col_offset && vcol + span <= max_vcol && vis_used + span <= pane_width) {
                        if (cp < 32 || (cp >= 0x7F && cp < 0xA0)) {
                            rstr += '?';
                            vis_used += 1;
                        } else {
                            rstr.append(line, b, (size_t)seq);
                            vis_used += span;
                        }
                    } else {
                        // Wide char straddling left or right horizontal clip edge: pad with space
                        for (int s = 0; s < span; s++) {
                            int cur_v = vcol + s;
                            if (cur_v >= p.col_offset && cur_v < max_vcol && vis_used < pane_width) {
                                rstr += ' ';
                                vis_used++;
                            }
                        }
                    }

                    vcol += span;
                    b += (size_t)seq;
                }

                rstr += CRESET;
                if (p.is_focused && ctx.has_selection && ctx.selection_linewise &&
                    is_byte_selected_in_pane(p.cursor_row, p.cursor_col, ctx, line_idx, 0, (int)line.size())) {
                    rstr += BG_VISUAL;
                    if (vis_used < pane_width) rstr.append((size_t)(pane_width - vis_used), ' ');
                    rstr += CRESET;
                } else if (use_curline_bg) {
                    rstr += BG_CURLINE;
                    if (vis_used < pane_width) rstr.append((size_t)(pane_width - vis_used), ' ');
                    rstr += CRESET;
                } else {
                    if (vis_used < pane_width) rstr.append((size_t)(pane_width - vis_used), ' ');
                }
            } else {
                rstr += BLU "~" CRESET;
                if (pane_width > 1) {
                    rstr.append((size_t)(pane_width - 1), ' ');
                }
            }

            out_rows.push_back(rstr);
        }
    }

    // Per-pane status bar at bottom of pane box
    std::string status_row;
    const char* mode_badge = "";
    const char* mode_color = "";

    if (p.is_focused) {
        mode_badge = " NORMAL ";
        mode_color = "\x1b[48;5;33m\x1b[97m" CBOLD;
        switch (ctx.mode) {
        case VIEW_MODE_INSERT:
            mode_badge = " INSERT ";
            mode_color = "\x1b[48;5;34m\x1b[97m" CBOLD;
            break;
        case VIEW_MODE_VISUAL:
            mode_badge = " VISUAL ";
            mode_color = "\x1b[48;5;135m\x1b[97m" CBOLD;
            break;
        case VIEW_MODE_VISUAL_LINE:
            mode_badge = " V-LINE ";
            mode_color = "\x1b[48;5;135m\x1b[97m" CBOLD;
            break;
        case VIEW_MODE_COMMAND:
            mode_badge = " COMMAND ";
            mode_color = "\x1b[48;5;166m\x1b[97m" CBOLD;
            break;
        case VIEW_MODE_SEARCH_FWD:
        case VIEW_MODE_SEARCH_BWD:
            mode_badge = " SEARCH ";
            mode_color = "\x1b[48;5;136m\x1b[16m" CBOLD;
            break;
        case VIEW_MODE_FINDER:
            mode_badge = " FIND ";
            mode_color = "\x1b[48;5;37m\x1b[97m" CBOLD;
            break;
        default:
            if (p.is_binary_view) {
                mode_badge = " HEX ";
                mode_color = "\x1b[48;5;30m\x1b[97m" CBOLD;
            }
            break;
        }
    }

    int badge_len = (int)strlen(mode_badge);
    if (badge_len > pane_width) {
        badge_len = 0;
        mode_badge = "";
    }

    std::string disp_name = p.buffer->name.empty() ? "[No Name]" : p.buffer->name;
    std::string flags_str;
    if (p.buffer->newfile && p.filetype != FT_EXPLORER && p.filetype != FT_COMPILER) flags_str += " [New]";
    if (p.buffer->modified) flags_str += " [+]";
    if (p.buffer->encoding == RLE) flags_str += " [RLE]";

    int total_lines = std::max(1, (int)p.buffer->lines.size());
    int pct = (total_lines > 1) ? (((p.cursor_row + 1) * 100) / total_lines) : 100;
    int cur_vcol = (!p.buffer->lines.empty() && p.cursor_row < (int)p.buffer->lines.size())
        ? byte_col_to_visual_col(p.buffer->lines[p.cursor_row], p.cursor_col, cfg.tab_size)
        : 0;

    char right_plain[128];
    snprintf(right_plain, sizeof(right_plain), " %s | %d:%d | %d%% ",
        filetype_name(p.filetype),
        p.cursor_row + 1,
        cur_vcol + 1,
        pct
    );
    int right_len = (int)strlen(right_plain);
    if (badge_len + right_len > pane_width) {
        snprintf(right_plain, sizeof(right_plain), " %d:%d ", p.cursor_row + 1, cur_vcol + 1);
        right_len = (int)strlen(right_plain);
        if (badge_len + right_len > pane_width) {
            right_plain[0] = '\0';
            right_len = 0;
        }
    }

    std::string left_plain = " " + disp_name + flags_str;
    int max_left = pane_width - badge_len - right_len;
    int left_vis = byte_col_to_visual_col(left_plain, (int)left_plain.size(), cfg.tab_size);
    if (max_left <= 1) {
        left_plain = "";
        left_vis = 0;
    } else if (left_vis > max_left) {
        if (max_left > 5) {
            int skip_v = left_vis - (max_left - 4);
            int cut_b = visual_col_to_byte_col(left_plain, skip_v, cfg.tab_size);
            cut_b = utf8_next_idx(left_plain, cut_b);
            left_plain = " ..." + left_plain.substr((size_t)std::min((int)left_plain.size(), cut_b));
        } else {
            int cut_b = visual_col_to_byte_col(left_plain, max_left, cfg.tab_size);
            left_plain = left_plain.substr(0, (size_t)cut_b);
        }
        left_vis = byte_col_to_visual_col(left_plain, (int)left_plain.size(), cfg.tab_size);
    }

    int gap = pane_width - badge_len - left_vis - right_len;
    if (gap < 0) gap = 0;

    if (badge_len > 0) {
        status_row += mode_color;
        status_row += mode_badge;
    }
    status_row += CRESET;
    status_row += p.is_focused ? (BG_STATUS BWHT) : (BG_TAB_IDLE BBLK);
    status_row += left_plain;
    if (gap > 0) status_row.append((size_t)gap, ' ');
    if (right_len > 0) {
        status_row += p.is_focused ? CYN : BBLK;
        status_row += right_plain;
    }
    status_row += CRESET;

    out_rows.push_back(status_row);
}

void render_viewport(viewport_t& viewport, render_context_t& ctx) {
    refresh_viewport_dimensions(viewport);

    editor_config_t default_cfg = init_default_config();
    const editor_config_t& cfg = ctx.config ? *ctx.config : default_cfg;

    bool show_tabs = (ctx.tabs.size() > 1);
    viewport.text_start_row = show_tabs ? 1 : 0;

    // Reserve rows for optional Ctrl+P fuzzy popup above bottom prompt row
    int popup_rows = 0;
    if (ctx.mode == VIEW_MODE_FINDER) {
        int items = std::max(1, (int)ctx.finder_items.size());
        popup_rows = std::min(items + 1, std::max(3, viewport.height / 3));
    }

    // Total area between top tab bar and bottom prompt/popup
    int main_area_height = viewport.height - 1 - viewport.text_start_row - popup_rows;
    if (main_area_height < 2) main_area_height = 2;

    std::string frame;
    frame.reserve((size_t)viewport.width * (size_t)viewport.height * 4);
    frame += VT_HIDE_CURSOR VT_HOME CRESET;

    // 1. Optional Top Buffer Tab Bar
    viewport.rendered_tabs.clear();
    if (show_tabs) {
        frame += BG_TAB_IDLE;
        int x = 0;
        for (size_t t = 0; t < ctx.tabs.size(); t++) {
            bool is_act = ((int)t == ctx.active_tab);
            std::string entry = " " + std::to_string(t + 1) + ":" + ctx.tabs[t].label;
            if (ctx.tabs[t].modified) entry += " [+]";
            entry += " ";

            if (x + (int)entry.size() > viewport.width) {
                if (x < viewport.width) entry = entry.substr(0, (size_t)(viewport.width - x));
                else break;
            }

            tab_item_t rendered = ctx.tabs[t];
            rendered.start_x = x;
            rendered.end_x = x + (int)entry.size();
            viewport.rendered_tabs.push_back(rendered);

            frame += is_act ? (BG_TAB_ACT CBOLD) : BG_TAB_IDLE;
            frame += entry;
            frame += CRESET BG_TAB_IDLE;
            x += (int)entry.size();

            if (x < viewport.width) {
                frame += "|";
                x++;
            }
        }
        frame += VT_CLEAR_EOL CRESET "\r\n";
    }

    // 2. Render Single Pane OR Vertical / Horizontal Split Panes
    bool has_valid_split = (ctx.split_mode == VIEW_SPLIT_VERTICAL && viewport.width >= 20 && ctx.secondary_pane.buffer != nullptr) ||
                           (ctx.split_mode == VIEW_SPLIT_HORIZONTAL && main_area_height >= 4 && ctx.secondary_pane.buffer != nullptr);

    pane_draw_input_t active_in;
    active_in.buffer = &viewport.buffer;
    active_in.filetype = viewport.filetype;
    active_in.cursor_row = viewport.cursor_row;
    active_in.cursor_col = viewport.cursor_col;
    active_in.scroll_offset = viewport.scroll_offset;
    active_in.col_offset = viewport.col_offset;
    active_in.is_binary_view = viewport.is_binary_view;
    active_in.is_focused = true;

    if (!has_valid_split) {
        int gw = 6;
        std::vector<std::string> rows;
        render_single_pane_box(active_in, viewport.width, main_area_height, cfg, ctx, gw, rows);

        viewport.cursor_row = active_in.cursor_row;
        viewport.cursor_col = active_in.cursor_col;
        viewport.scroll_offset = active_in.scroll_offset;
        viewport.col_offset = active_in.col_offset;
        viewport.gutter_width = gw;
        viewport.content_height = main_area_height - 1;
        viewport.rendered_pane_count = 1;
        viewport.active_pane_slot = 0;

        viewport.pane_rects[0] = {
            0, viewport.text_start_row, viewport.width, main_area_height,
            main_area_height - 1, gw, active_in.scroll_offset, active_in.col_offset
        };

        for (size_t r = 0; r < rows.size(); r++) {
            frame += rows[r];
            frame += VT_CLEAR_EOL "\r\n";
        }
    } else if (ctx.split_mode == VIEW_SPLIT_VERTICAL) {
        pane_draw_input_t sec_in;
        sec_in.buffer = ctx.secondary_pane.buffer;
        sec_in.filetype = ctx.secondary_pane.filetype;
        sec_in.cursor_row = ctx.secondary_pane.cursor_row;
        sec_in.cursor_col = ctx.secondary_pane.cursor_col;
        sec_in.scroll_offset = ctx.secondary_pane.scroll_offset;
        sec_in.col_offset = ctx.secondary_pane.col_offset;
        sec_in.is_binary_view = ctx.secondary_pane.is_binary_view;
        sec_in.is_focused = false;

        int pct = std::max(20, std::min(80, ctx.split_percent));
        int w0 = ((viewport.width - 1) * pct) / 100;
        if (w0 < 8) w0 = 8;
        int w1 = viewport.width - 1 - w0;
        if (w1 < 8) {
            w1 = 8;
            w0 = viewport.width - 1 - w1;
        }

        pane_draw_input_t& left_p = (ctx.active_pane_index == 0) ? active_in : sec_in;
        pane_draw_input_t& right_p = (ctx.active_pane_index == 0) ? sec_in : active_in;

        int gw_left = 4, gw_right = 4;
        std::vector<std::string> left_rows, right_rows;
        render_single_pane_box(left_p, w0, main_area_height, cfg, ctx, gw_left, left_rows);
        render_single_pane_box(right_p, w1, main_area_height, cfg, ctx, gw_right, right_rows);

        viewport.cursor_row = active_in.cursor_row;
        viewport.cursor_col = active_in.cursor_col;
        viewport.scroll_offset = active_in.scroll_offset;
        viewport.col_offset = active_in.col_offset;
        viewport.gutter_width = (ctx.active_pane_index == 0) ? gw_left : gw_right;
        viewport.content_height = main_area_height - 1;
        viewport.rendered_pane_count = 2;
        viewport.active_pane_slot = (ctx.active_pane_index == 0) ? 0 : 1;

        viewport.pane_rects[0] = {
            0, viewport.text_start_row, w0, main_area_height,
            main_area_height - 1, gw_left, left_p.scroll_offset, left_p.col_offset
        };
        viewport.pane_rects[1] = {
            w0 + 1, viewport.text_start_row, w1, main_area_height,
            main_area_height - 1, gw_right, right_p.scroll_offset, right_p.col_offset
        };

        for (int r = 0; r < main_area_height; r++) {
            frame += left_rows[r];
            frame += BBLK "\xE2\x94\x82" CRESET; // UTF-8 box-drawing vertical bar '│'
            frame += right_rows[r];
            frame += VT_CLEAR_EOL "\r\n";
        }
    } else {
        // Horizontal split (Top / Bottom)
        pane_draw_input_t sec_in;
        sec_in.buffer = ctx.secondary_pane.buffer;
        sec_in.filetype = ctx.secondary_pane.filetype;
        sec_in.cursor_row = ctx.secondary_pane.cursor_row;
        sec_in.cursor_col = ctx.secondary_pane.cursor_col;
        sec_in.scroll_offset = ctx.secondary_pane.scroll_offset;
        sec_in.col_offset = ctx.secondary_pane.col_offset;
        sec_in.is_binary_view = ctx.secondary_pane.is_binary_view;
        sec_in.is_focused = false;

        int pct = std::max(20, std::min(80, ctx.split_percent));
        int h0 = (main_area_height * pct) / 100;
        if (h0 < 2) h0 = 2;
        int h1 = main_area_height - h0;
        if (h1 < 2) {
            h1 = 2;
            h0 = main_area_height - h1;
        }

        pane_draw_input_t& top_p = (ctx.active_pane_index == 0) ? active_in : sec_in;
        pane_draw_input_t& bot_p = (ctx.active_pane_index == 0) ? sec_in : active_in;

        int gw_top = 4, gw_bot = 4;
        std::vector<std::string> top_rows, bot_rows;
        render_single_pane_box(top_p, viewport.width, h0, cfg, ctx, gw_top, top_rows);
        render_single_pane_box(bot_p, viewport.width, h1, cfg, ctx, gw_bot, bot_rows);

        viewport.cursor_row = active_in.cursor_row;
        viewport.cursor_col = active_in.cursor_col;
        viewport.scroll_offset = active_in.scroll_offset;
        viewport.col_offset = active_in.col_offset;
        viewport.gutter_width = (ctx.active_pane_index == 0) ? gw_top : gw_bot;
        viewport.content_height = ((ctx.active_pane_index == 0) ? h0 : h1) - 1;
        viewport.rendered_pane_count = 2;
        viewport.active_pane_slot = (ctx.active_pane_index == 0) ? 0 : 1;

        viewport.pane_rects[0] = {
            0, viewport.text_start_row, viewport.width, h0,
            h0 - 1, gw_top, top_p.scroll_offset, top_p.col_offset
        };
        viewport.pane_rects[1] = {
            0, viewport.text_start_row + h0, viewport.width, h1,
            h1 - 1, gw_bot, bot_p.scroll_offset, bot_p.col_offset
        };

        for (size_t r = 0; r < top_rows.size(); r++) {
            frame += top_rows[r];
            frame += VT_CLEAR_EOL "\r\n";
        }
        for (size_t r = 0; r < bot_rows.size(); r++) {
            frame += bot_rows[r];
            frame += VT_CLEAR_EOL "\r\n";
        }
    }

    // 3. Optional Ctrl+P Fuzzy File Finder Popup Panel
    if (popup_rows > 0) {
        frame += BG_STATUS BCYN CBOLD " Fuzzy File Finder ([Enter] Open, [Ctrl+V] V-Split, [Up/Down/Tab] Select, [Esc] Cancel)" CRESET BG_STATUS VT_CLEAR_EOL CRESET "\r\n";
        int list_rows = popup_rows - 1;
        for (int i = 0; i < list_rows; i++) {
            if (i < (int)ctx.finder_items.size()) {
                bool sel = (i == ctx.finder_selected);
                frame += sel ? (BG_TAB_ACT BYEL CBOLD " > ") : (BG_TAB_IDLE WHT "   ");
                std::string item = ctx.finder_items[i];
                if ((int)item.size() > viewport.width - 4) {
                    item = item.substr(0, (size_t)std::max(1, viewport.width - 4));
                }
                frame += item;
                frame += VT_CLEAR_EOL CRESET "\r\n";
            } else {
                frame += BG_TAB_IDLE;
                if (i == 0 && ctx.finder_items.empty()) {
                    frame += BBLK "   (no matching files)";
                }
                frame += VT_CLEAR_EOL CRESET "\r\n";
            }
        }
    }

    // 4. Bottom Command / Search / Finder / Message Line (row = height - 1)
    bool is_prompt = (ctx.mode == VIEW_MODE_COMMAND || ctx.mode == VIEW_MODE_SEARCH_FWD ||
                      ctx.mode == VIEW_MODE_SEARCH_BWD || ctx.mode == VIEW_MODE_FINDER);
    if (is_prompt) {
        std::string prefix = (ctx.mode == VIEW_MODE_FINDER) ? "Find> " : "";
        std::string cmd_vis = prefix + ctx.command_buffer;
        if ((int)cmd_vis.size() >= viewport.width) {
            cmd_vis = cmd_vis.substr(cmd_vis.size() - (size_t)(viewport.width - 1));
        }
        frame += BWHT;
        frame += cmd_vis;
        frame += CRESET;

        // Show completion hint on the right side of prompt if room allows
        if (!ctx.status_message.empty() && (int)cmd_vis.size() + 4 < viewport.width) {
            int avail = viewport.width - (int)cmd_vis.size() - 3;
            std::string hint = ctx.status_message;
            if ((int)hint.size() > avail) hint = hint.substr(0, (size_t)avail);
            frame += "   " BBLK;
            frame += hint;
            frame += CRESET;
        }
        frame += VT_CLEAR_EOL;
    } else {
        std::string msg = ctx.status_message;
        std::string pending = ctx.pending_keys;
        int max_msg = viewport.width - (int)pending.size() - 2;
        if (max_msg < 0) max_msg = 0;
        if ((int)msg.size() > max_msg) {
            msg = msg.substr(0, (size_t)max_msg);
        }

        if (!msg.empty()) {
            frame += ctx.status_is_error ? BRED : WHT;
            frame += msg;
            frame += CRESET;
        }

        if (!pending.empty()) {
            int pad = viewport.width - (int)msg.size() - (int)pending.size() - 1;
            if (pad > 0) frame.append((size_t)pad, ' ');
            frame += BYEL;
            frame += pending;
            frame += CRESET;
        }
        frame += VT_CLEAR_EOL;
    }

    // 5. Cursor Placement & Shape
    int term_x = 0;
    int term_y = 0;
    bool use_bar_cursor = false;

    const pane_rect_t& act_rect = viewport.pane_rects[viewport.active_pane_slot];
    int cur_vcol = 0;
    if (!viewport.buffer.lines.empty() && viewport.cursor_row < (int)viewport.buffer.lines.size()) {
        cur_vcol = byte_col_to_visual_col(viewport.buffer.lines[viewport.cursor_row], viewport.cursor_col, cfg.tab_size);
    }

    if (is_prompt) {
        term_y = viewport.height - 1;
        int prefix_len = (ctx.mode == VIEW_MODE_FINDER) ? 6 : 0;
        term_x = prefix_len + byte_col_to_visual_col(ctx.command_buffer, (int)ctx.command_buffer.size(), cfg.tab_size);
        if (term_x >= viewport.width) term_x = viewport.width - 1;
        use_bar_cursor = true;
    } else if (viewport.is_binary_view) {
        term_y = act_rect.y;
        term_x = act_rect.x + std::min(10, act_rect.width - 1);
        use_bar_cursor = false;
    } else {
        term_y = act_rect.y + (viewport.cursor_row - viewport.scroll_offset);
        term_x = act_rect.x + act_rect.gutter_width + (cur_vcol - viewport.col_offset);

        if (term_y < act_rect.y) term_y = act_rect.y;
        if (term_y >= act_rect.y + act_rect.content_height) {
            term_y = act_rect.y + std::max(0, act_rect.content_height - 1);
        }
        if (term_x < act_rect.x) term_x = act_rect.x;
        if (term_x >= act_rect.x + act_rect.width) {
            term_x = act_rect.x + act_rect.width - 1;
        }
        use_bar_cursor = (ctx.mode == VIEW_MODE_INSERT);
    }

    char cup_buf[48];
    snprintf(cup_buf, sizeof(cup_buf), "\x1b[%d;%dH%s%s",
        term_y + 1,
        term_x + 1,
        use_bar_cursor ? VT_CURSOR_BAR : VT_CURSOR_BLOCK,
        VT_SHOW_CURSOR
    );
    frame += cup_buf;

    HANDLE h_out = GetStdHandle(STD_OUTPUT_HANDLE);
    DWORD written = 0;
    WriteFile(h_out, frame.data(), (DWORD)frame.size(), &written, NULL);

    if (!viewport.original_state.vt_enabled) {
        COORD pos = { (SHORT)term_x, (SHORT)term_y };
        SetConsoleCursorPosition(h_out, pos);
    }
}

void cleanup_viewport(viewport_t& viewport) {
    restore_console_state(viewport);

    if (viewport.original_state.buffer != nullptr) {
        delete[] viewport.original_state.buffer;
        viewport.original_state.buffer = nullptr;
    }
}