#include "editor.hpp"

#include <algorithm>
#include <ctype.h>
#include <limits.h>
#include <stdio.h>
#include <string.h>

#include "../common/clipboard.hpp"
#include "../common/input.hpp"
#include "../common/utf8.hpp"
#include "../file/buffer.hpp"
#include "command.hpp"
#include "explore.hpp"
#include "motion.hpp"
#include "search.hpp"
#include "shell.hpp"
#include "textobj.hpp"

static std::string basename_only(const std::string& path) {
    if (path.empty()) return "[No Name]";
    if (path[0] == '[') {
        size_t close = path.find(']');
        if (close != std::string::npos) {
            return path.substr(0, close + 1);
        }
    }
    size_t pos = path.find_last_of("/\\");
    return (pos == std::string::npos) ? path : path.substr(pos + 1);
}

void editor_set_status(editor_t& editor, const std::string& msg, bool is_error) {
    editor.status_message = msg;
    editor.status_is_error = is_error;
}

void editor_save_undo(editor_t& editor) {
    push_undo_state(editor.stack, editor.viewport.buffer, editor.viewport.cursor_row, editor.viewport.cursor_col);
}

void editor_clamp_cursor(editor_t& editor) {
    std::vector<std::string>& lines = editor.viewport.buffer.lines;
    if (lines.empty()) {
        lines.push_back("");
    }
    if (editor.viewport.cursor_row < 0) editor.viewport.cursor_row = 0;
    if (editor.viewport.cursor_row >= (int)lines.size()) {
        editor.viewport.cursor_row = (int)lines.size() - 1;
    }

    const std::string& ln = lines[editor.viewport.cursor_row];
    int len = (int)ln.size();
    if (editor.mode == INSERT) {
        int clamped = std::max(0, std::min(len, editor.viewport.cursor_col));
        if (clamped < len) clamped = utf8_snap_left(ln, clamped);
        editor.viewport.cursor_col = clamped;
    } else {
        int max_col = utf8_last_char_idx(ln);
        int clamped = std::max(0, std::min(max_col, editor.viewport.cursor_col));
        clamped = utf8_snap_left(ln, clamped);
        editor.viewport.cursor_col = clamped;
    }
}

void editor_update_preferred_col(editor_t& editor) {
    const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
    editor.viewport.preferred_col = byte_col_to_visual_col(ln, editor.viewport.cursor_col, editor.config.tab_size);
}

void editor_clear_pending(editor_t& editor) {
    editor.count_prefix = 0;
    editor.op_count = 0;
    editor.pending_op = 0;
    editor.pending_textobj = 0;
    editor.pending_g_motion = false;
}

void editor_sync_active_slot(editor_t& editor) {
    if (editor.active_buffer < 0 || editor.active_buffer >= (int)editor.buffers.size()) return;
    buffer_slot_t& slot = editor.buffers[editor.active_buffer];
    slot.buffer = editor.viewport.buffer;
    slot.stack = editor.stack;
    slot.filetype = editor.viewport.filetype;
    slot.explorer_dir = editor.active_explorer_dir;
    slot.cursor_row = editor.viewport.cursor_row;
    slot.cursor_col = editor.viewport.cursor_col;
    slot.preferred_col = editor.viewport.preferred_col;
    slot.scroll_offset = editor.viewport.scroll_offset;
    slot.col_offset = editor.viewport.col_offset;
    slot.is_binary_view = editor.viewport.is_binary_view;
}

bool editor_switch_buffer(editor_t& editor, int target_index) {
    if (target_index < 0 || target_index >= (int)editor.buffers.size()) {
        return false;
    }
    editor_sync_active_slot(editor);

    editor.active_buffer = target_index;
    const buffer_slot_t& slot = editor.buffers[target_index];
    editor.viewport.buffer = slot.buffer;
    editor.stack = slot.stack;
    editor.viewport.filetype = slot.filetype;
    editor.active_explorer_dir = slot.explorer_dir;
    editor.viewport.cursor_row = slot.cursor_row;
    editor.viewport.cursor_col = slot.cursor_col;
    editor.viewport.preferred_col = slot.preferred_col;
    editor.viewport.scroll_offset = slot.scroll_offset;
    editor.viewport.col_offset = slot.col_offset;
    editor.viewport.is_binary_view = slot.is_binary_view;

    if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
        editor.mode = NORMAL;
    }
    editor_clear_pending(editor);
    editor_clamp_cursor(editor);

    if (is_buffer_externally_modified(editor.viewport.buffer)) {
        editor_set_status(editor, "Warning: File changed on disk (:e! to reload)", true);
    }
    return true;
}

int editor_open_file(editor_t& editor, const std::string& filename, encoding_flag_t eflag) {
    editor_sync_active_slot(editor);

    if (!filename.empty()) {
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (editor.buffers[i].buffer.name == filename) {
                return (int)i;
            }
        }
    }

    bool replace_scratch = (editor.buffers.size() == 1 &&
                            editor.split_layout == SPLIT_NONE &&
                            editor.buffers[0].buffer.name.empty() &&
                            !editor.buffers[0].buffer.modified &&
                            editor.buffers[0].buffer.lines.size() == 1 &&
                            editor.buffers[0].buffer.lines[0].empty());

    buffer_slot_t slot;
    slot.buffer = load_file(filename, eflag);
    slot.stack = init_stack();
    slot.filetype = detect_filetype(filename);
    slot.explorer_dir = "";
    slot.cursor_row = 0;
    slot.cursor_col = 0;
    slot.preferred_col = 0;
    slot.scroll_offset = 0;
    slot.col_offset = 0;
    slot.is_binary_view = false;

    if (replace_scratch) {
        editor.buffers[0] = slot;
        editor.active_buffer = -1;
        editor_switch_buffer(editor, 0);
        return 0;
    }

    editor.buffers.push_back(slot);
    return (int)editor.buffers.size() - 1;
}

bool editor_open_explorer(editor_t& editor, const std::string& dir_path) {
    std::string resolved;
    std::vector<std::string> lines;
    if (!build_explorer_listing(dir_path, resolved, lines)) {
        return false;
    }

    editor_sync_active_slot(editor);

    // Update existing explorer buffer in place if already viewing explorer, or find existing one
    int slot_idx = -1;
    if (editor.viewport.filetype == FT_EXPLORER && editor.active_buffer >= 0) {
        slot_idx = editor.active_buffer;
    } else {
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (editor.buffers[i].filetype == FT_EXPLORER) {
                slot_idx = (int)i;
                break;
            }
        }
    }

    file_buffer_t buf = create_empty_buffer();
    buf.name = "[Explorer] " + resolved;
    buf.lines = lines;
    buf.modified = false;
    buf.newfile = false;

    int initial_row = std::min(4, std::max(0, (int)lines.size() - 1));

    if (slot_idx >= 0) {
        editor.buffers[slot_idx].buffer = buf;
        editor.buffers[slot_idx].stack = init_stack();
        editor.buffers[slot_idx].filetype = FT_EXPLORER;
        editor.buffers[slot_idx].explorer_dir = resolved;
        editor.buffers[slot_idx].cursor_row = initial_row;
        editor.buffers[slot_idx].cursor_col = 0;
        editor.buffers[slot_idx].scroll_offset = 0;
        editor.buffers[slot_idx].col_offset = 0;
        editor.buffers[slot_idx].is_binary_view = false;
        if (slot_idx == editor.active_buffer) {
            editor.active_buffer = -1;
        }
        editor_switch_buffer(editor, slot_idx);
    } else {
        buffer_slot_t slot;
        slot.buffer = buf;
        slot.stack = init_stack();
        slot.filetype = FT_EXPLORER;
        slot.explorer_dir = resolved;
        slot.cursor_row = initial_row;
        slot.cursor_col = 0;
        slot.preferred_col = 0;
        slot.scroll_offset = 0;
        slot.col_offset = 0;
        slot.is_binary_view = false;

        bool replace_scratch = (editor.buffers.size() == 1 &&
                                editor.split_layout == SPLIT_NONE &&
                                editor.buffers[0].buffer.name.empty() &&
                                !editor.buffers[0].buffer.modified &&
                                editor.buffers[0].buffer.lines.size() == 1 &&
                                editor.buffers[0].buffer.lines[0].empty());
        if (replace_scratch) {
            editor.buffers[0] = slot;
            editor.active_buffer = -1;
            editor_switch_buffer(editor, 0);
        } else {
            editor.buffers.push_back(slot);
            editor_switch_buffer(editor, (int)editor.buffers.size() - 1);
        }
    }
    return true;
}

void editor_enter_finder(editor_t& editor) {
    scan_workspace_files(".", editor.finder_all_files, 4000);
    editor.command_buffer.clear();
    filter_fuzzy_files(editor.finder_all_files, "", editor.finder_matches, 10);
    editor.finder_selected = 0;
    editor.mode = FINDER;
    editor_clear_pending(editor);
}

bool editor_close_active_buffer(editor_t& editor, bool force) {
    if (editor.viewport.buffer.modified &&
        editor.viewport.filetype != FT_EXPLORER &&
        editor.viewport.filetype != FT_COMPILER &&
        !force) {
        editor_set_status(editor, "E37: No write since last change (use :bd! to override)", true);
        return false;
    }

    if (editor.buffers.size() <= 1) {
        editor.viewport.buffer = create_empty_buffer();
        editor.viewport.filetype = FT_PLAIN;
        editor.active_explorer_dir.clear();
        editor.viewport.cursor_row = 0;
        editor.viewport.cursor_col = 0;
        editor.viewport.preferred_col = 0;
        editor.viewport.scroll_offset = 0;
        editor.viewport.col_offset = 0;
        editor.stack = init_stack();
        editor.buffers.resize(1);
        editor.active_buffer = 0;
        if (editor.split_layout != SPLIT_NONE) {
            editor.inactive_pane.buffer_index = 0;
            editor.inactive_pane.cursor_row = 0;
            editor.inactive_pane.cursor_col = 0;
            editor.inactive_pane.scroll_offset = 0;
            editor.inactive_pane.col_offset = 0;
        }
        editor_sync_active_slot(editor);
        return true;
    }

    int closing = editor.active_buffer;
    editor.buffers.erase(editor.buffers.begin() + closing);
    int next_idx = std::min(closing, (int)editor.buffers.size() - 1);

    if (editor.split_layout != SPLIT_NONE) {
        if (editor.inactive_pane.buffer_index == closing) {
            editor.inactive_pane.buffer_index = next_idx;
            editor.inactive_pane.cursor_row = 0;
            editor.inactive_pane.cursor_col = 0;
            editor.inactive_pane.scroll_offset = 0;
        } else if (editor.inactive_pane.buffer_index > closing) {
            editor.inactive_pane.buffer_index--;
        }
    }

    editor.active_buffer = -1;
    editor_switch_buffer(editor, next_idx);
    return true;
}

void editor_open_split(editor_t& editor, split_layout_t layout, const std::string& filename) {
    if (layout == SPLIT_NONE) return;
    editor_sync_active_slot(editor);

    if (editor.split_layout == SPLIT_NONE) {
        editor.inactive_pane.buffer_index = editor.active_buffer;
        editor.inactive_pane.cursor_row = editor.viewport.cursor_row;
        editor.inactive_pane.cursor_col = editor.viewport.cursor_col;
        editor.inactive_pane.preferred_col = editor.viewport.preferred_col;
        editor.inactive_pane.scroll_offset = editor.viewport.scroll_offset;
        editor.inactive_pane.col_offset = editor.viewport.col_offset;
        editor.inactive_pane.is_binary_view = editor.viewport.is_binary_view;
        editor.split_layout = layout;
        editor.active_pane_index = 1; // Focus newly created right / bottom split
        editor.split_percent = 50;
    } else {
        editor.split_layout = layout;
    }

    if (!filename.empty()) {
        if (path_is_directory(filename)) {
            editor_open_explorer(editor, filename);
        } else {
            int idx = editor_open_file(editor, filename, NONE);
            if (idx >= 0) {
                editor_switch_buffer(editor, idx);
            }
        }
    }
}

void editor_toggle_split_focus(editor_t& editor) {
    if (editor.split_layout == SPLIT_NONE) return;

    // 1. Persist active buffer contents & undo stack into buffer table
    editor_sync_active_slot(editor);

    pane_state_t outgoing;
    outgoing.buffer_index = editor.active_buffer;
    outgoing.cursor_row = editor.viewport.cursor_row;
    outgoing.cursor_col = editor.viewport.cursor_col;
    outgoing.preferred_col = editor.viewport.preferred_col;
    outgoing.scroll_offset = editor.viewport.scroll_offset;
    outgoing.col_offset = editor.viewport.col_offset;
    outgoing.is_binary_view = editor.viewport.is_binary_view;

    // 2. Load incoming pane state and latest buffer contents from buffer table
    pane_state_t incoming = editor.inactive_pane;
    int target_buf = std::max(0, std::min((int)editor.buffers.size() - 1, incoming.buffer_index));
    const buffer_slot_t& slot = editor.buffers[target_buf];

    editor.active_buffer = target_buf;
    editor.viewport.buffer = slot.buffer;
    editor.stack = slot.stack;
    editor.viewport.filetype = slot.filetype;
    editor.active_explorer_dir = slot.explorer_dir;
    editor.viewport.cursor_row = incoming.cursor_row;
    editor.viewport.cursor_col = incoming.cursor_col;
    editor.viewport.preferred_col = incoming.preferred_col;
    editor.viewport.scroll_offset = incoming.scroll_offset;
    editor.viewport.col_offset = incoming.col_offset;
    editor.viewport.is_binary_view = incoming.is_binary_view;

    editor.inactive_pane = outgoing;
    editor.active_pane_index = 1 - editor.active_pane_index;

    if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
        editor.mode = NORMAL;
    }
    editor_clear_pending(editor);
    editor_clamp_cursor(editor);
}

void editor_focus_split_slot(editor_t& editor, int slot_index) {
    if (editor.split_layout == SPLIT_NONE) return;
    if (slot_index != editor.active_pane_index && (slot_index == 0 || slot_index == 1)) {
        editor_toggle_split_focus(editor);
    }
}

bool editor_close_active_split(editor_t& editor) {
    if (editor.split_layout == SPLIT_NONE) return false;
    // Toggle so inactive pane becomes active, then drop split
    editor_toggle_split_focus(editor);
    editor.split_layout = SPLIT_NONE;
    editor.active_pane_index = 0;
    return true;
}

void editor_close_other_split(editor_t& editor) {
    if (editor.split_layout == SPLIT_NONE) return;
    editor.split_layout = SPLIT_NONE;
    editor.active_pane_index = 0;
}

void editor_run_shell_command(editor_t& editor, const std::string& cmd, bool is_make) {
    editor_sync_active_slot(editor);

    std::vector<std::string> out_lines;
    unsigned long exit_code = 0;
    if (!run_shell_capture(cmd, out_lines, exit_code)) {
        editor_set_status(editor, "Failed to launch command: " + cmd, true);
        return;
    }

    if (is_make) {
        extract_quickfix_list(out_lines, editor.quickfix_list);
        editor.quickfix_index = -1;
    }

    std::vector<std::string> formatted;
    formatted.push_back("$ " + cmd);
    for (size_t i = 0; i < out_lines.size(); i++) {
        formatted.push_back(out_lines[i]);
    }
    formatted.push_back("");
    formatted.push_back("[Process exited with code " + std::to_string(exit_code) + "]");

    std::string buf_title = is_make ? "[Build Output]" : "[Shell Output]";
    int out_slot = -1;
    for (size_t i = 0; i < editor.buffers.size(); i++) {
        if (editor.buffers[i].buffer.name == buf_title) {
            out_slot = (int)i;
            break;
        }
    }

    file_buffer_t out_buf = create_empty_buffer();
    out_buf.name = buf_title;
    out_buf.lines = formatted;
    out_buf.modified = false;
    out_buf.newfile = false;

    if (out_slot >= 0) {
        editor.buffers[out_slot].buffer = out_buf;
        editor.buffers[out_slot].stack = init_stack();
        editor.buffers[out_slot].filetype = FT_COMPILER;
        editor.buffers[out_slot].cursor_row = 0;
        editor.buffers[out_slot].cursor_col = 0;
        editor.buffers[out_slot].scroll_offset = 0;
        if (editor.active_buffer == out_slot) {
            editor.viewport.buffer = out_buf;
            editor.viewport.filetype = FT_COMPILER;
            editor.viewport.cursor_row = 0;
            editor.viewport.cursor_col = 0;
        }
    } else {
        buffer_slot_t slot;
        slot.buffer = out_buf;
        slot.stack = init_stack();
        slot.filetype = FT_COMPILER;
        slot.explorer_dir = "";
        slot.cursor_row = 0;
        slot.cursor_col = 0;
        slot.preferred_col = 0;
        slot.scroll_offset = 0;
        slot.col_offset = 0;
        slot.is_binary_view = false;
        editor.buffers.push_back(slot);
        out_slot = (int)editor.buffers.size() - 1;
    }

    // Show output in bottom horizontal split while keeping focus on code (or update existing split)
    if (editor.split_layout == SPLIT_NONE) {
        editor.inactive_pane.buffer_index = out_slot;
        editor.inactive_pane.cursor_row = 0;
        editor.inactive_pane.cursor_col = 0;
        editor.inactive_pane.preferred_col = 0;
        editor.inactive_pane.scroll_offset = 0;
        editor.inactive_pane.col_offset = 0;
        editor.inactive_pane.is_binary_view = false;
        editor.split_layout = SPLIT_HORIZONTAL;
        editor.active_pane_index = 0; // Keep user's code focused on top!
        editor.split_percent = 65;
    } else if (editor.active_buffer != out_slot) {
        editor.inactive_pane.buffer_index = out_slot;
        editor.inactive_pane.cursor_row = 0;
        editor.inactive_pane.cursor_col = 0;
        editor.inactive_pane.scroll_offset = 0;
    }

    if (is_make) {
        if (exit_code == 0 && editor.quickfix_list.empty()) {
            editor_set_status(editor, "Build succeeded (exit 0)", false);
        } else {
            char msg[128];
            snprintf(msg, sizeof(msg), "Build finished (exit %lu, %zu diagnostic%s - :cn/:cp to jump)",
                exit_code,
                editor.quickfix_list.size(),
                editor.quickfix_list.size() == 1 ? "" : "s"
            );
            editor_set_status(editor, msg, exit_code != 0);
        }
    } else {
        editor_set_status(editor, "Command finished (exit " + std::to_string(exit_code) + ")", exit_code != 0);
    }
}

bool editor_jump_quickfix(editor_t& editor, int index) {
    if (index < 0 || index >= (int)editor.quickfix_list.size()) return false;
    editor.quickfix_index = index;
    const quickfix_item_t& qf = editor.quickfix_list[index];

    // If active pane is compiler/explorer output and another split exists, jump in the code pane!
    if (editor.split_layout != SPLIT_NONE &&
        (editor.viewport.filetype == FT_COMPILER || editor.viewport.filetype == FT_EXPLORER)) {
        editor_toggle_split_focus(editor);
    }

    int slot = editor_open_file(editor, qf.filename, NONE);
    if (slot < 0) return false;
    editor_switch_buffer(editor, slot);

    int nlines = (int)editor.viewport.buffer.lines.size();
    editor.viewport.cursor_row = std::max(0, std::min(nlines - 1, qf.line - 1));
    editor.viewport.cursor_col = std::max(0, qf.col - 1);
    editor_clamp_cursor(editor);
    editor_update_preferred_col(editor);

    char msg[256];
    snprintf(msg, sizeof(msg), "[%d/%zu] %s",
        index + 1, editor.quickfix_list.size(), qf.message.c_str()
    );
    editor_set_status(editor, msg, false);
    return true;
}

editor_t init_editor_files(const std::vector<std::string>& filenames, encoding_flag_t eflag, bool is_binary_view) {
    editor_t editor;
    editor.config = init_default_config();
    editor.mode = NORMAL;
    editor.active_buffer = 0;
    editor.active_explorer_dir = "";
    editor.split_layout = SPLIT_NONE;
    editor.active_pane_index = 0;
    editor.split_percent = 50;
    editor.inactive_pane = { 0, 0, 0, 0, 0, 0, false };
    editor.command_buffer = "";
    editor.status_message = "";
    editor.status_is_error = false;
    editor.history_index = -1;
    editor.finder_selected = 0;
    editor.quickfix_index = -1;
    editor.count_prefix = 0;
    editor.op_count = 0;
    editor.pending_op = 0;
    editor.pending_textobj = 0;
    editor.pending_g_motion = false;
    editor.rec_in_insert = false;
    editor.replaying_dot = false;
    editor.sel_anchor_row = 0;
    editor.sel_anchor_col = 0;
    editor.search_query = "";
    editor.search_forward_dir = true;
    editor.mouse_dragging = false;

    std::vector<std::string> targets = filenames;
    if (targets.empty()) {
        targets.push_back("");
    }

    for (size_t i = 0; i < targets.size(); i++) {
        buffer_slot_t slot;
        if (!targets[i].empty() && path_is_directory(targets[i])) {
            std::string resolved;
            std::vector<std::string> exp_lines;
            build_explorer_listing(targets[i], resolved, exp_lines);
            slot.buffer = create_empty_buffer();
            slot.buffer.name = "[Explorer] " + resolved;
            slot.buffer.lines = exp_lines;
            slot.buffer.modified = false;
            slot.buffer.newfile = false;
            slot.filetype = FT_EXPLORER;
            slot.explorer_dir = resolved;
            slot.cursor_row = std::min(4, std::max(0, (int)exp_lines.size() - 1));
        } else {
            slot.buffer = load_file(targets[i], eflag);
            slot.filetype = detect_filetype(targets[i]);
            slot.explorer_dir = "";
            slot.cursor_row = 0;
        }
        slot.stack = init_stack();
        slot.cursor_col = 0;
        slot.preferred_col = 0;
        slot.scroll_offset = 0;
        slot.col_offset = 0;
        slot.is_binary_view = is_binary_view;
        editor.buffers.push_back(slot);
    }

    init_console_input();
    editor.viewport = init_viewport(editor.buffers[0].buffer);
    editor.viewport.filetype = editor.buffers[0].filetype;
    editor.active_explorer_dir = editor.buffers[0].explorer_dir;
    editor.viewport.cursor_row = editor.buffers[0].cursor_row;
    editor.viewport.is_binary_view = is_binary_view;
    editor.stack = editor.buffers[0].stack;

    load_wimrc(editor);
    return editor;
}

editor_t init_editor(const std::string& filename, encoding_flag_t eflag, bool is_binary_view) {
    std::vector<std::string> files;
    if (!filename.empty()) files.push_back(filename);
    return init_editor_files(files, eflag, is_binary_view);
}

static int effective_total_count(const editor_t& editor) {
    int c1 = (editor.op_count > 0) ? editor.op_count : 1;
    int c2 = (editor.count_prefix > 0) ? editor.count_prefix : 1;
    return c1 * c2;
}

static void apply_pending_operator_to_range(
    editor_t& editor,
    char op,
    cursor_pos_t start,
    cursor_pos_t target,
    bool linewise,
    bool inclusive
) {
    if (op == 'y') {
        yank_text_range(editor, start, target, linewise, inclusive);
        cursor_pos_t top = (start.row < target.row || (start.row == target.row && start.col <= target.col)) ? start : target;
        editor.viewport.cursor_row = top.row;
        editor.viewport.cursor_col = top.col;
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
    } else if (op == 'd') {
        editor_save_undo(editor);
        delete_text_range(editor, start, target, linewise, inclusive, true);
    } else if (op == 'c') {
        editor_save_undo(editor);
        if (linewise) {
            int r1 = std::min(start.row, target.row);
            int r2 = std::max(start.row, target.row);
            std::string indent;
            const std::string& first = editor.viewport.buffer.lines[r1];
            size_t nb = 0;
            while (nb < first.size() && (first[nb] == ' ' || first[nb] == '\t')) nb++;
            if (editor.config.auto_indent && nb > 0) {
                indent = first.substr(0, nb);
            }
            yank_text_range(editor, { r1, 0 }, { r2, 0 }, true, true);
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
            delete_text_range(editor, start, target, false, inclusive, true);
            editor.mode = INSERT;
        }
        editor_update_preferred_col(editor);
    } else if (op == '>' || op == '<') {
        indent_lines(editor, start.row, target.row, op == '>');
    } else if (op == 'C') {
        toggle_line_comments(editor, start.row, target.row);
    }
}

static void apply_text_object_command(editor_t& editor, char op, bool inner, char obj_key) {
    text_object_range_t tr = compute_text_object(
        editor.viewport.buffer.lines,
        editor.viewport.cursor_row,
        editor.viewport.cursor_col,
        inner,
        obj_key
    );
    if (!tr.valid) return;

    if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
        if (!tr.empty_spot && !tr.empty_block_lines) {
            editor.mode = tr.linewise ? VISUAL_LINE : VISUAL;
            editor.sel_anchor_row = tr.start.row;
            editor.sel_anchor_col = tr.start.col;
            editor.viewport.cursor_row = tr.end.row;
            editor.viewport.cursor_col = tr.end.col;
            editor_clamp_cursor(editor);
            editor_update_preferred_col(editor);
        }
        return;
    }

    if (tr.empty_spot) {
        if (op == 'c') {
            editor_save_undo(editor);
            editor.mode = INSERT;
            editor.viewport.cursor_row = tr.start.row;
            editor.viewport.cursor_col = tr.start.col;
            editor_update_preferred_col(editor);
        }
        return;
    }

    if (tr.empty_block_lines) {
        if (op == 'c') {
            editor_save_undo(editor);
            const std::string& o_ln = editor.viewport.buffer.lines[tr.start.row];
            std::string indent;
            size_t i = 0;
            while (i < o_ln.size() && (o_ln[i] == ' ' || o_ln[i] == '\t')) indent += o_ln[i++];
            indent += editor.config.expand_tab ? std::string((size_t)editor.config.tab_size, ' ') : "\t";
            editor.viewport.buffer.lines.insert(editor.viewport.buffer.lines.begin() + tr.start.row + 1, indent);
            editor.viewport.cursor_row = tr.start.row + 1;
            editor.viewport.cursor_col = (int)indent.size();
            editor.viewport.buffer.modified = true;
            editor.mode = INSERT;
            editor_update_preferred_col(editor);
        }
        return;
    }

    apply_pending_operator_to_range(editor, op, tr.start, tr.end, tr.linewise, tr.inclusive);
}

static bool handle_window_ctrl_w_key(editor_t& editor, const input_event_t& evt) {
    int k = evt.ch;
    if (evt.special == SKEY_LEFT) k = 'h';
    else if (evt.special == SKEY_RIGHT) k = 'l';
    else if (evt.special == SKEY_UP) k = 'k';
    else if (evt.special == SKEY_DOWN) k = 'j';

    switch (k) {
    case 'w':
        editor_toggle_split_focus(editor);
        return true;
    case 'h':
        if (editor.split_layout == SPLIT_VERTICAL) editor_focus_split_slot(editor, 0);
        return true;
    case 'l':
        if (editor.split_layout == SPLIT_VERTICAL) editor_focus_split_slot(editor, 1);
        return true;
    case 'k':
        if (editor.split_layout == SPLIT_HORIZONTAL) editor_focus_split_slot(editor, 0);
        return true;
    case 'j':
        if (editor.split_layout == SPLIT_HORIZONTAL) editor_focus_split_slot(editor, 1);
        return true;
    case 'v':
        editor_open_split(editor, SPLIT_VERTICAL, "");
        return true;
    case 's':
        editor_open_split(editor, SPLIT_HORIZONTAL, "");
        return true;
    case 'c':
    case 'q':
        editor_close_active_split(editor);
        return true;
    case 'o':
        editor_close_other_split(editor);
        return true;
    case 'x':
        if (editor.split_layout != SPLIT_NONE) {
            editor.active_pane_index = 1 - editor.active_pane_index;
        }
        return true;
    case '=':
        editor.split_percent = 50;
        return true;
    case '>':
    case '+':
        editor.split_percent = std::min(80, editor.split_percent + 5);
        return true;
    case '<':
    case '-':
        editor.split_percent = std::max(20, editor.split_percent - 5);
        return true;
    default:
        return true;
    }
}

static bool handle_special_buffer_keys(editor_t& editor, const input_event_t& evt) {
    // Explorer directory tree interactions
    if (editor.viewport.filetype == FT_EXPLORER && editor.mode == NORMAL && editor.pending_op == 0) {
        const std::string& cur_line = editor.viewport.buffer.lines[editor.viewport.cursor_row];

        if (evt.special == SKEY_ENTER || evt.ch == 'l' || evt.ch == 'v' || evt.ch == 's') {
            std::string target_path;
            bool is_dir = false;
            if (!resolve_explorer_entry(editor.active_explorer_dir, cur_line, target_path, is_dir)) {
                return true;
            }
            if (is_dir) {
                editor_open_explorer(editor, target_path);
            } else if (evt.ch == 'v') {
                if (editor.split_layout != SPLIT_NONE) {
                    editor_toggle_split_focus(editor);
                    int idx = editor_open_file(editor, target_path, NONE);
                    if (idx >= 0) editor_switch_buffer(editor, idx);
                } else {
                    editor_open_split(editor, SPLIT_VERTICAL, target_path);
                }
            } else if (evt.ch == 's') {
                editor_open_split(editor, SPLIT_HORIZONTAL, target_path);
            } else {
                int idx = editor_open_file(editor, target_path, NONE);
                if (idx >= 0) editor_switch_buffer(editor, idx);
            }
            return true;
        }

        if (evt.ch == '-' || evt.ch == 'h' || evt.special == SKEY_BACKSPACE) {
            editor_open_explorer(editor, editor.active_explorer_dir + "\\..");
            return true;
        }
        if (evt.ch == 'r') {
            editor_open_explorer(editor, editor.active_explorer_dir);
            return true;
        }
    }

    // Compiler / shell output interactions (`Enter` jumps to error line, `q` closes split)
    if (editor.viewport.filetype == FT_COMPILER && editor.mode == NORMAL && editor.pending_op == 0) {
        if (evt.special == SKEY_ENTER) {
            const std::string& cur_line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
            quickfix_item_t item;
            if (parse_diagnostic_line(cur_line, item)) {
                if (editor.split_layout != SPLIT_NONE) {
                    editor_toggle_split_focus(editor);
                }
                int slot = editor_open_file(editor, item.filename, NONE);
                if (slot >= 0) {
                    editor_switch_buffer(editor, slot);
                    int nlines = (int)editor.viewport.buffer.lines.size();
                    editor.viewport.cursor_row = std::max(0, std::min(nlines - 1, item.line - 1));
                    editor.viewport.cursor_col = std::max(0, item.col - 1);
                    editor_clamp_cursor(editor);
                    editor_update_preferred_col(editor);
                }
            }
            return true;
        }
        if (evt.ch == 'q') {
            if (editor.split_layout != SPLIT_NONE) {
                editor_close_active_split(editor);
            } else {
                editor_close_active_buffer(editor, true);
            }
            return true;
        }
    }

    return false;
}

static bool handle_shared_special_navigation(editor_t& editor, const input_event_t& evt) {
    int half_page = std::max(1, editor.viewport.content_height / 2);
    int full_page = std::max(1, editor.viewport.content_height - 1);

    if (evt.special == SKEY_UP) {
        if (editor.viewport.is_binary_view) {
            if (editor.viewport.scroll_offset > 0) editor.viewport.scroll_offset--;
        } else {
            move_cursor_vertical(editor, -1);
        }
        return true;
    }
    if (evt.special == SKEY_DOWN) {
        if (editor.viewport.is_binary_view) {
            editor.viewport.scroll_offset++;
        } else {
            move_cursor_vertical(editor, 1);
        }
        return true;
    }
    if (evt.special == SKEY_LEFT && !editor.viewport.is_binary_view) {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        editor.viewport.cursor_col = utf8_prev_idx(ln, editor.viewport.cursor_col);
        editor_update_preferred_col(editor);
        return true;
    }
    if (evt.special == SKEY_RIGHT && !editor.viewport.is_binary_view) {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        int max_c = (editor.mode == INSERT) ? (int)ln.size() : utf8_last_char_idx(ln);
        if (editor.viewport.cursor_col < max_c) {
            editor.viewport.cursor_col = std::min(max_c, utf8_next_idx(ln, editor.viewport.cursor_col));
        }
        editor_update_preferred_col(editor);
        return true;
    }
    if (evt.special == SKEY_HOME && !editor.viewport.is_binary_view) {
        editor.viewport.cursor_col = 0;
        editor_update_preferred_col(editor);
        return true;
    }
    if (evt.special == SKEY_END && !editor.viewport.is_binary_view) {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        editor.viewport.cursor_col = (editor.mode == INSERT) ? (int)ln.size() : utf8_last_char_idx(ln);
        editor_update_preferred_col(editor);
        return true;
    }
    if (evt.special == SKEY_PGUP) {
        if (editor.viewport.is_binary_view) {
            editor.viewport.scroll_offset = std::max(0, editor.viewport.scroll_offset - full_page);
        } else {
            move_cursor_vertical(editor, -full_page);
        }
        return true;
    }
    if (evt.special == SKEY_PGDN) {
        if (editor.viewport.is_binary_view) {
            editor.viewport.scroll_offset += full_page;
        } else {
            move_cursor_vertical(editor, full_page);
        }
        return true;
    }

    if (evt.ctrl && editor.mode != INSERT) {
        if (evt.ch == 'd') {
            if (editor.viewport.is_binary_view) editor.viewport.scroll_offset += half_page;
            else move_cursor_vertical(editor, half_page);
            return true;
        }
        if (evt.ch == 'u') {
            if (editor.viewport.is_binary_view) editor.viewport.scroll_offset = std::max(0, editor.viewport.scroll_offset - half_page);
            else move_cursor_vertical(editor, -half_page);
            return true;
        }
        if (evt.ch == 'f') {
            move_cursor_vertical(editor, full_page);
            return true;
        }
        if (evt.ch == 'b') {
            move_cursor_vertical(editor, -full_page);
            return true;
        }
    }

    return false;
}

static void replay_dot_change(editor_t& editor, int count_override) {
    if (editor.last_change_events.empty() || editor.replaying_dot) return;

    std::vector<input_event_t> seq;
    size_t start_idx = 0;

    if (count_override > 0) {
        while (start_idx < editor.last_change_events.size()) {
            const input_event_t& e = editor.last_change_events[start_idx];
            if (!e.ctrl && !e.alt && e.special == SKEY_NONE && e.ch >= '0' && e.ch <= '9') {
                start_idx++;
            } else {
                break;
            }
        }
        std::string digits = std::to_string(count_override);
        for (size_t i = 0; i < digits.size(); i++) {
            input_event_t d = {};
            d.type = EVT_KEY;
            d.ch = digits[i];
            d.utf8[0] = digits[i];
            d.utf8[1] = '\0';
            seq.push_back(d);
        }
    }

    for (size_t i = start_idx; i < editor.last_change_events.size(); i++) {
        seq.push_back(editor.last_change_events[i]);
    }

    editor.replaying_dot = true;
    for (size_t i = 0; i < seq.size(); i++) {
        editor_dispatch_key_event(editor, seq[i]);
    }
    editor.replaying_dot = false;
}

static void handle_normal_and_visual_mode(editor_t& editor, const input_event_t& evt) {
    // 0. Pending `Ctrl+W` window split command
    if (editor.pending_op == 'W') {
        editor_clear_pending(editor);
        handle_window_ctrl_w_key(editor, evt);
        return;
    }

    // Global Ctrl shortcuts in Normal / Visual mode
    if (evt.ctrl) {
        if (evt.ch == 's') {
            execute_ex_command_line(editor, "w");
            return;
        }
        if (evt.ch == 'w') {
            editor_clear_pending(editor);
            editor.pending_op = 'W';
            return;
        }
        if (evt.ch == 'p' && !editor.replaying_dot) {
            editor_enter_finder(editor);
            return;
        }
        if (evt.ch == '/' && !editor.viewport.is_binary_view) {
            if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
                int r1 = editor.sel_anchor_row;
                int r2 = editor.viewport.cursor_row;
                editor.mode = NORMAL;
                toggle_line_comments(editor, r1, r2);
            } else {
                int cnt = std::max(1, editor.count_prefix);
                toggle_line_comments(editor, editor.viewport.cursor_row, editor.viewport.cursor_row + cnt - 1);
            }
            editor_clear_pending(editor);
            return;
        }
        if (evt.ch == 'r' && editor.mode == NORMAL && !editor.viewport.is_binary_view) {
            editor_clear_pending(editor);
            if (redo_state(editor.stack, editor.viewport.buffer, editor.viewport.cursor_row, editor.viewport.cursor_col)) {
                editor_clamp_cursor(editor);
                editor_update_preferred_col(editor);
                editor_set_status(editor, "Redone");
            } else {
                editor_set_status(editor, "Already at newest change");
            }
            return;
        }
    }

    if (evt.special == SKEY_ESCAPE) {
        editor_clear_pending(editor);
        if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
            editor.mode = NORMAL;
        }
        return;
    }

    // Special buffer actions (Explorer / Compiler Output)
    if (handle_special_buffer_keys(editor, evt)) {
        return;
    }

    if (handle_shared_special_navigation(editor, evt)) {
        editor_clear_pending(editor);
        return;
    }

    // 1. Handle `r<utf8_char>` single-character replace pending state
    if (editor.pending_op == 'r') {
        int cnt = effective_total_count(editor);
        editor_clear_pending(editor);
        if (!editor.viewport.is_binary_view && evt.utf8[0] != '\0') {
            std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
            int pos = editor.viewport.cursor_col;
            int end_pos = pos;
            int valid_chars = 0;
            while (valid_chars < cnt && end_pos < (int)ln.size()) {
                end_pos = utf8_next_idx(ln, end_pos);
                valid_chars++;
            }
            if (valid_chars == cnt) {
                editor_save_undo(editor);
                std::string rep;
                for (int i = 0; i < cnt; i++) rep += evt.utf8;
                ln.replace((size_t)pos, (size_t)(end_pos - pos), rep);
                editor.viewport.cursor_col = pos + (int)strlen(evt.utf8) * (cnt - 1);
                editor.viewport.buffer.modified = true;
                editor_clamp_cursor(editor);
                editor_update_preferred_col(editor);
            }
        }
        return;
    }

    int key = evt.ch;
    if (key == 0) return;

    if (editor.pending_op == 0 && editor.pending_textobj == 0 && editor.count_prefix == 0) {
        editor.status_message.clear();
        editor.status_is_error = false;
    }

    // 2. Pending text-object modifier (`ci<obj>`, `da<obj>`, `vi<obj>`)
    if (editor.pending_textobj != 0) {
        bool inner = (editor.pending_textobj == 'i');
        char op = editor.pending_op;
        editor_clear_pending(editor);
        apply_text_object_command(editor, op, inner, (char)key);
        return;
    }

    // 3. Handle `g` prefix (`gg`, `gt`, `gT`, `gc` comment operator!)
    if (editor.pending_op == 'g') {
        int cnt = effective_total_count(editor);
        bool had_count = (editor.op_count > 0 || editor.count_prefix > 0);

        if (key == 'c') {
            if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
                int r1 = editor.sel_anchor_row;
                int r2 = editor.viewport.cursor_row;
                editor_clear_pending(editor);
                editor.mode = NORMAL;
                toggle_line_comments(editor, r1, r2);
            } else {
                // Transition `gc` into comment operator `'C'` (`gcc`, `gcj`, `gc}`, `gcG`!)
                editor.pending_op = 'C';
            }
            return;
        }

        editor_clear_pending(editor);
        if (key == 'g') {
            int target_row = had_count ? std::max(0, std::min((int)editor.viewport.buffer.lines.size() - 1, cnt - 1)) : 0;
            editor.viewport.cursor_row = target_row;
            const std::string& ln = editor.viewport.buffer.lines[target_row];
            int nb = 0;
            while (nb < (int)ln.size() && (ln[nb] == ' ' || ln[nb] == '\t')) nb++;
            editor.viewport.cursor_col = nb;
            editor_clamp_cursor(editor);
            editor_update_preferred_col(editor);
        } else if (key == 't') {
            if (!editor.buffers.empty()) {
                int nxt = had_count ? (cnt - 1) : ((editor.active_buffer + 1) % (int)editor.buffers.size());
                editor_switch_buffer(editor, nxt);
            }
        } else if (key == 'T') {
            if (!editor.buffers.empty()) {
                int n = (int)editor.buffers.size();
                int prv = (editor.active_buffer - 1 + n) % n;
                editor_switch_buffer(editor, prv);
            }
        }
        return;
    }

    // 4. Accumulate numeric count prefix
    if ((key >= '1' && key <= '9') || (key == '0' && editor.count_prefix > 0)) {
        if (editor.count_prefix < 10000) {
            editor.count_prefix = editor.count_prefix * 10 + (key - '0');
        }
        return;
    }

    // 5. Enter Command or Search prompt
    if (key == ':' && !editor.replaying_dot) {
        reset_ex_completion();
        editor.history_index = -1;
        if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
            int r1 = std::min(editor.sel_anchor_row, editor.viewport.cursor_row) + 1;
            int r2 = std::max(editor.sel_anchor_row, editor.viewport.cursor_row) + 1;
            editor.mode = COMMAND;
            editor.command_buffer = ":" + std::to_string(r1) + "," + std::to_string(r2);
        } else {
            editor.mode = COMMAND;
            editor.command_buffer = ":";
        }
        editor_clear_pending(editor);
        return;
    }
    if ((key == '/' || key == '?') && !editor.viewport.is_binary_view && !editor.replaying_dot) {
        editor.history_index = -1;
        editor.mode = (key == '/') ? SEARCH_FWD : SEARCH_BWD;
        editor.command_buffer = std::string(1, (char)key);
        editor_clear_pending(editor);
        return;
    }

    if (editor.viewport.is_binary_view) {
        if (key == 'j') editor.viewport.scroll_offset += std::max(1, editor.count_prefix);
        else if (key == 'k') editor.viewport.scroll_offset = std::max(0, editor.viewport.scroll_offset - std::max(1, editor.count_prefix));
        else if (key == 'g') editor.viewport.scroll_offset = 0;
        editor_clear_pending(editor);
        return;
    }

    // 6. Visual mode actions (including `viw`, `va"`, `vi{`, `gc`)
    if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
        if (key == 'i' || key == 'a') {
            editor.pending_textobj = (char)key;
            return;
        }
        if (key == 'g') {
            editor.op_count = editor.count_prefix;
            editor.count_prefix = 0;
            editor.pending_op = 'g';
            return;
        }
        if (handle_visual_action(editor, key)) {
            editor_clear_pending(editor);
            return;
        }
    }

    // 7. Operator-pending resolution (`dd`, `dgg`, `gcc`, `ciw`, `da"`, `3dw`, etc.)
    if (editor.pending_op != 0) {
        char op = editor.pending_op;
        int cnt = effective_total_count(editor);
        bool had_cnt = (editor.op_count > 0 || editor.count_prefix > 0);

        if (editor.pending_g_motion) {
            editor_clear_pending(editor);
            if (key == 'g') {
                int target_row = had_cnt
                    ? std::max(0, std::min((int)editor.viewport.buffer.lines.size() - 1, cnt - 1))
                    : 0;
                apply_pending_operator_to_range(
                    editor, op, { editor.viewport.cursor_row, 0 }, { target_row, 0 }, true, true
                );
            }
            return;
        }

        if (key == 'g') {
            editor.pending_g_motion = true;
            return;
        }

        // Text object starter `i` / `a` after `d`, `c`, `y`
        if ((key == 'i' || key == 'a') && (op == 'd' || op == 'c' || op == 'y')) {
            editor.pending_textobj = (char)key;
            return;
        }

        // Double operator linewise (`dd`, `cc`, `yy`, `>>`, `<<`, `gcc` where op == 'C' and key == 'c')
        if ((key == op && (op == 'd' || op == 'c' || op == 'y' || op == '>' || op == '<')) ||
            (op == 'C' && key == 'c')) {
            editor_clear_pending(editor);
            int end_row = std::min((int)editor.viewport.buffer.lines.size() - 1, editor.viewport.cursor_row + cnt - 1);
            apply_pending_operator_to_range(editor, op, { editor.viewport.cursor_row, 0 }, { end_row, 0 }, true, true);
            return;
        }

        cursor_pos_t target;
        bool linewise = false;
        bool inclusive = false;
        if (compute_motion_target(editor, key, cnt, target, linewise, inclusive)) {
            editor_clear_pending(editor);
            apply_pending_operator_to_range(
                editor, op, { editor.viewport.cursor_row, editor.viewport.cursor_col }, target, linewise, inclusive
            );
        } else {
            editor_clear_pending(editor);
        }
        return;
    }

    // 8. Standard Motions
    int cnt = (editor.count_prefix > 0) ? editor.count_prefix : 1;
    cursor_pos_t motion_target;
    bool motion_lw = false, motion_inc = false;
    if (compute_motion_target(editor, key, cnt, motion_target, motion_lw, motion_inc)) {
        editor.viewport.cursor_row = motion_target.row;
        editor.viewport.cursor_col = motion_target.col;
        editor_clamp_cursor(editor);
        if (key == '$') {
            editor.viewport.preferred_col = INT_MAX / 2;
        } else if (key != 'j' && key != 'k') {
            editor_update_preferred_col(editor);
        }
        editor_clear_pending(editor);
        return;
    }

    // Search next / previous (`n`, `N`, `*`)
    if (key == 'n' || key == 'N') {
        bool dir = (key == 'n') ? editor.search_forward_dir : !editor.search_forward_dir;
        for (int i = 0; i < cnt; i++) {
            if (!editor_find_match(editor, dir, false)) break;
        }
        editor_clear_pending(editor);
        return;
    }
    if (key == '*') {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        int c = editor.viewport.cursor_col;
        if (c < (int)ln.size() && (isalnum((unsigned char)ln[c]) || ln[c] == '_')) {
            int s = c, e = c;
            while (s > 0 && (isalnum((unsigned char)ln[s - 1]) || ln[s - 1] == '_')) s--;
            while (e + 1 < (int)ln.size() && (isalnum((unsigned char)ln[e + 1]) || ln[e + 1] == '_')) e++;
            editor.search_query = ln.substr((size_t)s, (size_t)(e - s + 1));
            editor.search_forward_dir = true;
            editor_find_match(editor, true, false);
        }
        editor_clear_pending(editor);
        return;
    }

    if (editor.mode != NORMAL) {
        editor_clear_pending(editor);
        return;
    }

    // Prevent accidental text edits inside read-only Explorer / Output views
    if (editor.viewport.filetype == FT_EXPLORER || editor.viewport.filetype == FT_COMPILER) {
        if (key == 'g') {
            editor.op_count = editor.count_prefix;
            editor.count_prefix = 0;
            editor.pending_op = 'g';
            return;
        }
        editor_clear_pending(editor);
        return;
    }

    // 9. Dot repeat (`.`)
    if (key == '.') {
        int override_cnt = editor.count_prefix;
        editor_clear_pending(editor);
        replay_dot_change(editor, override_cnt);
        return;
    }

    // 10. Normal-Mode Operators & Commands
    switch (key) {
    case 'd':
    case 'c':
    case 'y':
    case '>':
    case '<':
    case 'g':
    case 'r':
        editor.op_count = editor.count_prefix;
        editor.count_prefix = 0;
        editor.pending_op = (char)key;
        return;

    case 'v':
        editor.mode = VISUAL;
        editor.sel_anchor_row = editor.viewport.cursor_row;
        editor.sel_anchor_col = editor.viewport.cursor_col;
        break;

    case 'V':
        editor.mode = VISUAL_LINE;
        editor.sel_anchor_row = editor.viewport.cursor_row;
        editor.sel_anchor_col = 0;
        break;

    case 'i':
        editor_save_undo(editor);
        editor.mode = INSERT;
        break;

    case 'I': {
        editor_save_undo(editor);
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        int nb = 0;
        while (nb < (int)ln.size() && (ln[nb] == ' ' || ln[nb] == '\t')) nb++;
        editor.viewport.cursor_col = nb;
        editor.mode = INSERT;
        editor_update_preferred_col(editor);
        break;
    }

    case 'a': {
        editor_save_undo(editor);
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        editor.mode = INSERT;
        if (editor.viewport.cursor_col < (int)ln.size()) {
            editor.viewport.cursor_col = utf8_next_idx(ln, editor.viewport.cursor_col);
        }
        editor_update_preferred_col(editor);
        break;
    }

    case 'A':
        editor_save_undo(editor);
        editor.mode = INSERT;
        editor.viewport.cursor_col = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].size();
        editor_update_preferred_col(editor);
        break;

    case 'o': {
        editor_save_undo(editor);
        const std::string& cur = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        std::string indent;
        if (editor.config.auto_indent) {
            size_t i = 0;
            while (i < cur.size() && (cur[i] == ' ' || cur[i] == '\t')) indent += cur[i++];
            for (int k = (int)cur.size() - 1; k >= 0; k--) {
                if (cur[k] != ' ' && cur[k] != '\t') {
                    if (cur[k] == '{' || (editor.viewport.filetype == FT_PYTHON && cur[k] == ':')) {
                        indent += editor.config.expand_tab
                            ? std::string((size_t)editor.config.tab_size, ' ')
                            : "\t";
                    }
                    break;
                }
            }
        }
        editor.viewport.cursor_row++;
        editor.viewport.buffer.lines.insert(
            editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row,
            indent
        );
        editor.viewport.cursor_col = (int)indent.size();
        editor.viewport.buffer.modified = true;
        editor.mode = INSERT;
        editor_update_preferred_col(editor);
        break;
    }

    case 'O': {
        editor_save_undo(editor);
        const std::string& cur = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        std::string indent;
        if (editor.config.auto_indent) {
            size_t i = 0;
            while (i < cur.size() && (cur[i] == ' ' || cur[i] == '\t')) indent += cur[i++];
            if (i < cur.size() && (cur[i] == '}' || cur[i] == ')' || cur[i] == ']')) {
                indent += editor.config.expand_tab
                    ? std::string((size_t)editor.config.tab_size, ' ')
                    : "\t";
            }
        }
        editor.viewport.buffer.lines.insert(
            editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row,
            indent
        );
        editor.viewport.cursor_col = (int)indent.size();
        editor.viewport.buffer.modified = true;
        editor.mode = INSERT;
        editor_update_preferred_col(editor);
        break;
    }

    case 'x': {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (!ln.empty()) {
            editor_save_undo(editor);
            int end_c = editor.viewport.cursor_col;
            for (int i = 1; i < cnt; i++) {
                int nxt = utf8_next_idx(ln, end_c);
                if (nxt >= (int)ln.size()) break;
                end_c = nxt;
            }
            delete_text_range(
                editor,
                { editor.viewport.cursor_row, editor.viewport.cursor_col },
                { editor.viewport.cursor_row, end_c },
                false, true, true
            );
        }
        break;
    }

    case 'X': {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (editor.viewport.cursor_col > 0) {
            editor_save_undo(editor);
            int prev_end = utf8_prev_idx(ln, editor.viewport.cursor_col);
            int start_c = prev_end;
            for (int i = 1; i < cnt && start_c > 0; i++) {
                start_c = utf8_prev_idx(ln, start_c);
            }
            delete_text_range(
                editor,
                { editor.viewport.cursor_row, start_c },
                { editor.viewport.cursor_row, prev_end },
                false, true, true
            );
        }
        break;
    }

    case 'D': {
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (!ln.empty()) {
            editor_save_undo(editor);
            delete_text_range(
                editor,
                { editor.viewport.cursor_row, editor.viewport.cursor_col },
                { editor.viewport.cursor_row, utf8_last_char_idx(ln) },
                false, true, true
            );
        }
        break;
    }

    case 'C': {
        editor_save_undo(editor);
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (!ln.empty()) {
            delete_text_range(
                editor,
                { editor.viewport.cursor_row, editor.viewport.cursor_col },
                { editor.viewport.cursor_row, utf8_last_char_idx(ln) },
                false, true, true
            );
            editor.mode = INSERT;
            editor.viewport.cursor_col = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].size();
        } else {
            editor.mode = INSERT;
        }
        editor_update_preferred_col(editor);
        break;
    }

    case 's': {
        editor_save_undo(editor);
        const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (!ln.empty()) {
            int start_c = editor.viewport.cursor_col;
            int end_c = start_c;
            for (int i = 1; i < cnt; i++) {
                int nxt = utf8_next_idx(ln, end_c);
                if (nxt >= (int)ln.size()) break;
                end_c = nxt;
            }
            delete_text_range(
                editor,
                { editor.viewport.cursor_row, start_c },
                { editor.viewport.cursor_row, end_c },
                false, true, true
            );
            editor.mode = INSERT;
            editor.viewport.cursor_col = start_c;
        } else {
            editor.mode = INSERT;
        }
        editor_update_preferred_col(editor);
        break;
    }

    case 'S': {
        int end_row = std::min((int)editor.viewport.buffer.lines.size() - 1, editor.viewport.cursor_row + cnt - 1);
        apply_pending_operator_to_range(editor, 'c', { editor.viewport.cursor_row, 0 }, { end_row, 0 }, true, true);
        break;
    }

    case 'Y': {
        int end_row = std::min((int)editor.viewport.buffer.lines.size() - 1, editor.viewport.cursor_row + cnt - 1);
        yank_text_range(editor, { editor.viewport.cursor_row, 0 }, { end_row, 0 }, true, true);
        break;
    }

    case 'p':
        paste_from_clipboard(editor, true, cnt);
        break;

    case 'P':
        paste_from_clipboard(editor, false, cnt);
        break;

    case 'J':
        join_lines_at_cursor(editor, cnt);
        break;

    case '~': {
        std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
        if (!ln.empty()) {
            editor_save_undo(editor);
            for (int i = 0; i < cnt && editor.viewport.cursor_col < (int)ln.size(); i++) {
                unsigned char ch = (unsigned char)ln[editor.viewport.cursor_col];
                if (isupper(ch)) ln[editor.viewport.cursor_col] = (char)tolower(ch);
                else if (islower(ch)) ln[editor.viewport.cursor_col] = (char)toupper(ch);
                int nxt = utf8_next_idx(ln, editor.viewport.cursor_col);
                if (nxt < (int)ln.size()) {
                    editor.viewport.cursor_col = nxt;
                }
            }
            editor.viewport.buffer.modified = true;
            editor_update_preferred_col(editor);
        }
        break;
    }

    case 'u':
        if (undo_state(editor.stack, editor.viewport.buffer, editor.viewport.cursor_row, editor.viewport.cursor_col)) {
            editor_clamp_cursor(editor);
            editor_update_preferred_col(editor);
            editor_set_status(editor, "Undone");
        } else {
            editor_set_status(editor, "Already at oldest change");
        }
        break;

    default:
        break;
    }

    editor_clear_pending(editor);
}

static void handle_insert_mode(editor_t& editor, const input_event_t& evt) {
    if (evt.special == SKEY_ESCAPE || (evt.ctrl && evt.ch == 'c')) {
        editor.mode = NORMAL;
        if (editor.viewport.cursor_col > 0) {
            const std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
            editor.viewport.cursor_col = utf8_prev_idx(ln, editor.viewport.cursor_col);
        }
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
        return;
    }

    if (evt.ctrl && evt.ch == 's') {
        execute_ex_command_line(editor, "w");
        return;
    }

    if (evt.ctrl && evt.ch == '/') {
        toggle_line_comments(editor, editor.viewport.cursor_row, editor.viewport.cursor_row);
        return;
    }

    if (evt.ctrl && evt.ch == 'v') {
        paste_from_clipboard(editor, false, 1);
        return;
    }

    if (evt.special == SKEY_BACKSPACE || (evt.ctrl && evt.ch == 'h')) {
        backspace_smart(editor);
        return;
    }
    if (evt.special == SKEY_DELETE) {
        delete_forward_char(editor);
        return;
    }
    if (evt.special == SKEY_ENTER) {
        insert_newline_smart(editor, evt.is_paste_burst);
        return;
    }
    if (evt.special == SKEY_TAB) {
        if (evt.shift) {
            int prev_col = editor.viewport.cursor_col;
            std::string& ln = editor.viewport.buffer.lines[editor.viewport.cursor_row];
            if (!ln.empty()) {
                int tab_w = editor.config.tab_size > 0 ? editor.config.tab_size : 4;
                int rem = 0;
                if (ln[0] == '\t') rem = 1;
                else {
                    while (rem < tab_w && rem < (int)ln.size() && ln[rem] == ' ') rem++;
                }
                if (rem > 0) {
                    ln.erase(0, (size_t)rem);
                    editor.viewport.cursor_col = std::max(0, prev_col - rem);
                    editor.viewport.buffer.modified = true;
                    editor_update_preferred_col(editor);
                }
            }
        } else {
            insert_tab_smart(editor);
        }
        return;
    }

    if (handle_shared_special_navigation(editor, evt)) {
        return;
    }

    if (!evt.ctrl && !evt.alt && evt.utf8[0] != '\0') {
        insert_utf8_smart(editor, evt.utf8, evt.is_paste_burst);
    }
}

static void navigate_prompt_history(editor_t& editor, bool older) {
    char lead = editor.command_buffer.empty() ? ':' : editor.command_buffer[0];
    const std::vector<std::string>& hist = (editor.mode == COMMAND) ? editor.cmd_history : editor.search_history;
    if (hist.empty()) return;

    if (editor.history_index < 0) {
        editor.history_draft = (editor.command_buffer.size() > 1) ? editor.command_buffer.substr(1) : "";
    }

    int idx = (editor.history_index < 0) ? (int)hist.size() : editor.history_index;
    if (older) {
        for (int k = idx - 1; k >= 0; k--) {
            if (editor.history_draft.empty() || hist[k].rfind(editor.history_draft, 0) == 0) {
                editor.history_index = k;
                editor.command_buffer = std::string(1, lead) + hist[k];
                return;
            }
        }
    } else {
        if (editor.history_index < 0) return;
        for (int k = idx + 1; k < (int)hist.size(); k++) {
            if (editor.history_draft.empty() || hist[k].rfind(editor.history_draft, 0) == 0) {
                editor.history_index = k;
                editor.command_buffer = std::string(1, lead) + hist[k];
                return;
            }
        }
        editor.history_index = -1;
        editor.command_buffer = std::string(1, lead) + editor.history_draft;
    }
}

static void push_history_unique(std::vector<std::string>& hist, const std::string& entry) {
    if (entry.empty()) return;
    if (!hist.empty() && hist.back() == entry) return;
    if (hist.size() >= 100) hist.erase(hist.begin());
    hist.push_back(entry);
}

static bool handle_prompt_mode(editor_t& editor, const input_event_t& evt) {
    // Ctrl+P Fuzzy File Finder Popup Mode
    if (editor.mode == FINDER) {
        if (evt.special == SKEY_ESCAPE || (evt.ctrl && evt.ch == 'c')) {
            editor.mode = NORMAL;
            editor.command_buffer.clear();
            editor.status_message.clear();
            return true;
        }
        if (evt.special == SKEY_UP || (evt.ctrl && evt.ch == 'k') || (evt.special == SKEY_TAB && evt.shift)) {
            if (!editor.finder_matches.empty()) {
                int n = (int)editor.finder_matches.size();
                editor.finder_selected = (editor.finder_selected - 1 + n) % n;
            }
            return true;
        }
        if (evt.special == SKEY_DOWN || (evt.ctrl && evt.ch == 'j') || (evt.special == SKEY_TAB && !evt.shift)) {
            if (!editor.finder_matches.empty()) {
                int n = (int)editor.finder_matches.size();
                editor.finder_selected = (editor.finder_selected + 1) % n;
            }
            return true;
        }
        if (evt.special == SKEY_ENTER || (evt.ctrl && evt.ch == 'v')) {
            bool in_vsplit = (evt.ctrl && evt.ch == 'v');
            std::string chosen;
            if (editor.finder_selected >= 0 && editor.finder_selected < (int)editor.finder_matches.size()) {
                chosen = editor.finder_matches[editor.finder_selected];
            }
            editor.mode = NORMAL;
            editor.command_buffer.clear();
            if (!chosen.empty()) {
                if (in_vsplit) {
                    editor_open_split(editor, SPLIT_VERTICAL, chosen);
                } else {
                    int idx = editor_open_file(editor, chosen, NONE);
                    if (idx >= 0) editor_switch_buffer(editor, idx);
                }
            }
            return true;
        }
        if (evt.special == SKEY_BACKSPACE) {
            if (!editor.command_buffer.empty()) {
                int prev = utf8_prev_idx(editor.command_buffer, (int)editor.command_buffer.size());
                editor.command_buffer.erase((size_t)prev);
                filter_fuzzy_files(editor.finder_all_files, editor.command_buffer, editor.finder_matches, 10);
                editor.finder_selected = 0;
            }
            return true;
        }
        if (!evt.ctrl && !evt.alt && evt.utf8[0] != '\0') {
            editor.command_buffer += evt.utf8;
            filter_fuzzy_files(editor.finder_all_files, editor.command_buffer, editor.finder_matches, 10);
            editor.finder_selected = 0;
        }
        return true;
    }

    // Standard `:` Command & `/` / `?` Search Prompts
    if (evt.special == SKEY_ESCAPE || (evt.ctrl && evt.ch == 'c')) {
        reset_ex_completion();
        editor.mode = NORMAL;
        editor.command_buffer.clear();
        editor.status_message.clear();
        return true;
    }

    if (evt.special == SKEY_UP) {
        reset_ex_completion();
        navigate_prompt_history(editor, true);
        return true;
    }
    if (evt.special == SKEY_DOWN) {
        reset_ex_completion();
        navigate_prompt_history(editor, false);
        return true;
    }

    if (evt.special == SKEY_TAB && editor.mode == COMMAND) {
        std::string hint;
        complete_ex_prompt(editor.command_buffer, evt.shift, hint);
        editor.status_message = hint;
        editor.status_is_error = false;
        return true;
    }

    if (evt.special == SKEY_BACKSPACE) {
        reset_ex_completion();
        editor.status_message.clear();
        if (editor.command_buffer.size() > 1) {
            int prev = utf8_prev_idx(editor.command_buffer, (int)editor.command_buffer.size());
            if (prev < 1) prev = 1;
            editor.command_buffer.erase((size_t)prev);
        } else {
            editor.mode = NORMAL;
            editor.command_buffer.clear();
        }
        return true;
    }

    if (evt.special == SKEY_ENTER) {
        reset_ex_completion();
        editor.status_message.clear();
        std::string body = (editor.command_buffer.size() > 1) ? editor.command_buffer.substr(1) : "";
        editor_mode_t prompt_kind = editor.mode;
        editor.mode = NORMAL;
        editor.command_buffer.clear();

        if (prompt_kind == COMMAND) {
            push_history_unique(editor.cmd_history, body);
            return execute_ex_command_line(editor, body);
        } else {
            if (!body.empty()) {
                editor.search_query = body;
                push_history_unique(editor.search_history, body);
            }
            editor.search_forward_dir = (prompt_kind == SEARCH_FWD);
            editor_find_match(editor, editor.search_forward_dir, false);
            return true;
        }
    }

    if (evt.ctrl && evt.ch == 'v') {
        reset_ex_completion();
        clipboard_data_t clip = clipboard_get(editor.config.sync_clipboard);
        for (size_t i = 0; i < clip.text.size(); i++) {
            char c = clip.text[i];
            if (c != '\r' && c != '\n') editor.command_buffer += c;
        }
        return true;
    }

    if (!evt.ctrl && !evt.alt && evt.utf8[0] != '\0') {
        reset_ex_completion();
        editor.status_message.clear();
        editor.history_index = -1;
        editor.command_buffer += evt.utf8;
    }

    return true;
}

static void handle_mouse_event(editor_t& editor, const input_event_t& evt) {
    if (evt.type == EVT_MOUSE_WHEEL) {
        int step = (evt.wheel_delta > 0) ? -3 : 3;
        int max_scroll = std::max(0, (int)editor.viewport.buffer.lines.size() - 1);
        editor.viewport.scroll_offset = std::max(0, std::min(max_scroll, editor.viewport.scroll_offset + step));
        if (!editor.viewport.is_binary_view) {
            int top = editor.viewport.scroll_offset;
            int bot = top + editor.viewport.content_height - 1;
            if (editor.viewport.cursor_row < top) {
                move_cursor_vertical(editor, top - editor.viewport.cursor_row);
            } else if (editor.viewport.cursor_row > bot) {
                move_cursor_vertical(editor, bot - editor.viewport.cursor_row);
            }
        }
        return;
    }

    if (evt.type == EVT_MOUSE_RELEASE) {
        editor.mouse_dragging = false;
        return;
    }

    if (evt.type == EVT_MOUSE_CLICK || evt.type == EVT_MOUSE_DRAG) {
        // Click on top buffer tab bar
        if (evt.type == EVT_MOUSE_CLICK && editor.viewport.text_start_row == 1 && evt.mouse_y == 0) {
            for (size_t i = 0; i < editor.viewport.rendered_tabs.size(); i++) {
                if (evt.mouse_x >= editor.viewport.rendered_tabs[i].start_x &&
                    evt.mouse_x < editor.viewport.rendered_tabs[i].end_x) {
                    editor_switch_buffer(editor, (int)i);
                    return;
                }
            }
            return;
        }

        // Hit-test split panes (focus clicked pane automatically!)
        int hit_slot = -1;
        for (int s = 0; s < editor.viewport.rendered_pane_count; s++) {
            const pane_rect_t& pr = editor.viewport.pane_rects[s];
            if (evt.mouse_x >= pr.x && evt.mouse_x < pr.x + pr.width &&
                evt.mouse_y >= pr.y && evt.mouse_y < pr.y + pr.height) {
                hit_slot = s;
                break;
            }
        }
        if (hit_slot < 0) return;

        if (evt.type == EVT_MOUSE_CLICK && editor.viewport.rendered_pane_count == 2 &&
            hit_slot != editor.viewport.active_pane_slot) {
            editor_toggle_split_focus(editor);
        }

        if (editor.viewport.is_binary_view) return;

        const pane_rect_t& pr = editor.viewport.pane_rects[hit_slot];
        if (evt.mouse_y >= pr.y + pr.content_height) return; // clicked pane status bar

        int target_row = pr.scroll_offset + (evt.mouse_y - pr.y);
        int nlines = (int)editor.viewport.buffer.lines.size();
        if (target_row < 0) target_row = 0;
        if (target_row >= nlines) target_row = nlines - 1;

        int target_vcol = pr.col_offset + std::max(0, evt.mouse_x - (pr.x + pr.gutter_width));
        int target_col = visual_col_to_byte_col(
            editor.viewport.buffer.lines[target_row], target_vcol, editor.config.tab_size
        );

        if (evt.type == EVT_MOUSE_CLICK) {
            if (editor.mode == VISUAL || editor.mode == VISUAL_LINE) {
                editor.mode = NORMAL;
            }
            editor.viewport.cursor_row = target_row;
            editor.viewport.cursor_col = target_col;
            editor_clamp_cursor(editor);
            editor_update_preferred_col(editor);
            editor.sel_anchor_row = editor.viewport.cursor_row;
            editor.sel_anchor_col = editor.viewport.cursor_col;
            editor.mouse_dragging = true;
        } else if (evt.type == EVT_MOUSE_DRAG && editor.mouse_dragging) {
            if (target_row != editor.sel_anchor_row || target_col != editor.sel_anchor_col) {
                if (editor.mode == NORMAL &&
                    editor.viewport.filetype != FT_EXPLORER &&
                    editor.viewport.filetype != FT_COMPILER) {
                    editor.mode = VISUAL;
                }
                editor.viewport.cursor_row = target_row;
                editor.viewport.cursor_col = target_col;
                editor_clamp_cursor(editor);
                editor_update_preferred_col(editor);
            }
        }
    }
}

static std::string build_pending_keys_display(const editor_t& editor) {
    std::string out;
    if (editor.op_count > 0) out += std::to_string(editor.op_count);
    if (editor.pending_op == 'W') out += "^W";
    else if (editor.pending_op == 'C') out += "gc";
    else if (editor.pending_op != 0) out += editor.pending_op;
    if (editor.pending_textobj != 0) out += editor.pending_textobj;
    if (editor.pending_g_motion) out += 'g';
    if (editor.count_prefix > 0) out += std::to_string(editor.count_prefix);
    return out;
}

bool editor_dispatch_key_event(editor_t& editor, const input_event_t& evt) {
    bool can_record = (!editor.replaying_dot &&
                       editor.viewport.filetype != FT_EXPLORER &&
                       editor.viewport.filetype != FT_COMPILER &&
                       !editor.viewport.is_binary_view);

    switch (editor.mode) {
    case NORMAL:
    case VISUAL:
    case VISUAL_LINE: {
        bool was_idle_normal = (editor.mode == NORMAL &&
                                editor.pending_op == 0 &&
                                editor.pending_textobj == 0 &&
                                editor.count_prefix == 0);
        int prev_state_id = editor.stack.current_state_id;
        bool is_undo_or_dot = (!evt.ctrl && (evt.ch == 'u' || evt.ch == '.')) ||
                              (evt.ctrl && (evt.ch == 'r' || evt.ch == 'w' || evt.ch == 'p' || evt.ch == 's'));

        if (can_record && editor.mode == NORMAL) {
            if (was_idle_normal && !is_undo_or_dot) {
                editor.rec_buffer.clear();
            }
            if (!is_undo_or_dot) {
                editor.rec_buffer.push_back(evt);
            }
        }

        handle_normal_and_visual_mode(editor, evt);

        if (can_record) {
            if (is_undo_or_dot || editor.mode == COMMAND ||
                editor.mode == SEARCH_FWD || editor.mode == SEARCH_BWD || editor.mode == FINDER) {
                editor.rec_buffer.clear();
                editor.rec_in_insert = false;
            } else if (editor.mode == INSERT) {
                editor.rec_in_insert = true;
            } else if (editor.mode == NORMAL &&
                       editor.pending_op == 0 &&
                       editor.pending_textobj == 0 &&
                       editor.count_prefix == 0) {
                if (editor.stack.current_state_id != prev_state_id && !editor.rec_buffer.empty()) {
                    editor.last_change_events = editor.rec_buffer;
                }
                editor.rec_buffer.clear();
            }
        }
        return true;
    }

    case INSERT:
        if (can_record && editor.rec_in_insert) {
            editor.rec_buffer.push_back(evt);
        }
        handle_insert_mode(editor, evt);
        if (can_record && editor.rec_in_insert && editor.mode == NORMAL) {
            editor.last_change_events = editor.rec_buffer;
            editor.rec_buffer.clear();
            editor.rec_in_insert = false;
        }
        return true;

    case COMMAND:
    case SEARCH_FWD:
    case SEARCH_BWD:
    case FINDER:
        return handle_prompt_mode(editor, evt);

    default:
        return false;
    }
}

bool editor_dispatch_event(editor_t& editor, const input_event_t& evt) {
    if (evt.type == EVT_NONE || evt.type == EVT_RESIZE) {
        return true;
    }
    if (evt.type == EVT_MOUSE_WHEEL || evt.type == EVT_MOUSE_CLICK ||
        evt.type == EVT_MOUSE_DRAG || evt.type == EVT_MOUSE_RELEASE) {
        handle_mouse_event(editor, evt);
        return true;
    }
    return editor_dispatch_key_event(editor, evt);
}

void editor_update(editor_t& editor) {
    bool running = true;

    while (running) {
        editor_sync_active_slot(editor);

        render_context_t ctx;
        ctx.mode = (int)editor.mode;
        ctx.config = &editor.config;
        ctx.command_buffer = editor.command_buffer;
        ctx.status_message = editor.status_message;
        ctx.status_is_error = editor.status_is_error;
        ctx.pending_keys = build_pending_keys_display(editor);
        ctx.has_selection = (editor.mode == VISUAL || editor.mode == VISUAL_LINE);
        ctx.selection_linewise = (editor.mode == VISUAL_LINE);
        ctx.sel_start_row = editor.sel_anchor_row;
        ctx.sel_start_col = editor.sel_anchor_col;
        ctx.search_query = editor.search_query;
        ctx.active_tab = editor.active_buffer;
        ctx.split_mode = (int)editor.split_layout;
        ctx.active_pane_index = editor.active_pane_index;
        ctx.split_percent = editor.split_percent;
        ctx.secondary_pane = { nullptr, FT_PLAIN, 0, 0, 0, 0, false };
        ctx.finder_items = editor.finder_matches;
        ctx.finder_selected = editor.finder_selected;

        if (editor.split_layout != SPLIT_NONE && !editor.buffers.empty()) {
            int sec_idx = std::max(0, std::min((int)editor.buffers.size() - 1, editor.inactive_pane.buffer_index));
            const buffer_slot_t& sec_slot = editor.buffers[sec_idx];
            ctx.secondary_pane.buffer = &sec_slot.buffer;
            ctx.secondary_pane.filetype = sec_slot.filetype;
            ctx.secondary_pane.cursor_row = editor.inactive_pane.cursor_row;
            ctx.secondary_pane.cursor_col = editor.inactive_pane.cursor_col;
            ctx.secondary_pane.scroll_offset = editor.inactive_pane.scroll_offset;
            ctx.secondary_pane.col_offset = editor.inactive_pane.col_offset;
            ctx.secondary_pane.is_binary_view = editor.inactive_pane.is_binary_view;
        }

        ctx.tabs.reserve(editor.buffers.size());
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            tab_item_t tab;
            tab.label = basename_only(editor.buffers[i].buffer.name);
            tab.modified = editor.buffers[i].buffer.modified;
            tab.start_x = 0;
            tab.end_x = 0;
            ctx.tabs.push_back(tab);
        }

        render_viewport(editor.viewport, ctx);

        input_event_t evt = read_input_event();
        if (evt.type == EVT_NONE || evt.type == EVT_RESIZE) {
            continue;
        }

        if (evt.type == EVT_MOUSE_WHEEL || evt.type == EVT_MOUSE_CLICK ||
            evt.type == EVT_MOUSE_DRAG || evt.type == EVT_MOUSE_RELEASE) {
            handle_mouse_event(editor, evt);
            continue;
        }

        running = editor_dispatch_key_event(editor, evt);
    }
}

void cleanup_editor(editor_t& editor) {
    cleanup_viewport(editor.viewport);
    cleanup_console_input();
}
