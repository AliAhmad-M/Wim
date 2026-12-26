#define _CRT_SECURE_NO_WARNINGS

#include "command.hpp"
#include "explore.hpp"
#include "search.hpp"
#include "shell.hpp"
#include "../view/syntax.hpp"

#include <algorithm>
#include <ctype.h>
#include <fstream>
#include <stdio.h>
#include <stdlib.h>

static std::string trim_ws(const std::string& s) {
    size_t a = 0;
    while (a < s.size() && (s[a] == ' ' || s[a] == '\t' || s[a] == '\r' || s[a] == '\n')) a++;
    size_t b = s.size();
    while (b > a && (s[b - 1] == ' ' || s[b - 1] == '\t' || s[b - 1] == '\r' || s[b - 1] == '\n')) b--;
    return s.substr(a, b - a);
}

static bool is_all_digits(const std::string& s) {
    if (s.empty()) return false;
    for (size_t i = 0; i < s.size(); i++) {
        if (!isdigit((unsigned char)s[i])) return false;
    }
    return true;
}

static bool any_buffer_modified(editor_t& editor) {
    editor_sync_active_slot(editor);
    for (size_t i = 0; i < editor.buffers.size(); i++) {
        if (editor.buffers[i].buffer.modified &&
            editor.buffers[i].filetype != FT_EXPLORER &&
            editor.buffers[i].filetype != FT_COMPILER) {
            return true;
        }
    }
    return false;
}

static bool save_active_buffer_cmd(editor_t& editor, const std::string& args_raw, bool force_overwrite) {
    if (editor.viewport.filetype == FT_EXPLORER || editor.viewport.filetype == FT_COMPILER) {
        editor_set_status(editor, "E382: Cannot write special scratch buffer", true);
        return false;
    }

    std::string args = trim_ws(args_raw);
    encoding_flag_t eflag = editor.viewport.buffer.encoding;
    std::string target_name;
    bool target_changed = false;

    if (!args.empty()) {
        if (args == "-rle") {
            eflag = RLE;
        } else if (args.rfind("-rle ", 0) == 0) {
            eflag = RLE;
            target_name = trim_ws(args.substr(5));
        } else {
            target_name = args;
        }
    }

    if (!target_name.empty() && target_name != editor.viewport.buffer.name) {
        target_changed = true;
    }

    // External modification guard (when writing existing file without `!`)
    if (!force_overwrite && !target_changed && is_buffer_externally_modified(editor.viewport.buffer)) {
        editor_set_status(editor, "E505: File changed on disk! Use :w! to overwrite or :e! to reload", true);
        return false;
    }

    if (!target_name.empty()) {
        editor.viewport.buffer.name = target_name;
        editor.viewport.filetype = detect_filetype(target_name);
    }

    if (editor.viewport.buffer.name.empty()) {
        editor_set_status(editor, "E32: No file name (use :w <filename>)", true);
        return false;
    }

    int rc = save_file(editor.viewport.buffer, eflag);
    if (rc != 0) {
        editor_set_status(editor, "E212: Cannot open \"" + editor.viewport.buffer.name + "\" for writing", true);
        return false;
    }

    mark_stack_saved(editor.stack);
    editor_sync_active_slot(editor);

    char msg[256];
    snprintf(msg, sizeof(msg), "\"%s\" %zuL written%s",
        editor.viewport.buffer.name.c_str(),
        editor.viewport.buffer.lines.size(),
        (eflag == RLE) ? " [RLE]" : ""
    );
    editor_set_status(editor, msg, false);
    return true;
}

static void apply_set_option(editor_t& editor, const std::string& token) {
    editor_config_t& cfg = editor.config;

    size_t eq = token.find('=');
    if (eq != std::string::npos) {
        std::string key = trim_ws(token.substr(0, eq));
        std::string val = trim_ws(token.substr(eq + 1));

        if (key == "tabstop" || key == "ts") {
            int n = atoi(val.c_str());
            if (n >= 1 && n <= 16) {
                cfg.tab_size = n;
                editor_set_status(editor, "tabstop=" + std::to_string(n));
            } else {
                editor_set_status(editor, "Invalid tabstop (1..16)", true);
            }
        } else if (key == "fileformat" || key == "ff") {
            if (val == "dos" || val == "crlf") {
                editor.viewport.buffer.eol = EOL_CRLF;
                editor.viewport.buffer.modified = true;
                editor_set_status(editor, "fileformat=dos (CRLF)");
            } else if (val == "unix" || val == "lf") {
                editor.viewport.buffer.eol = EOL_LF;
                editor.viewport.buffer.modified = true;
                editor_set_status(editor, "fileformat=unix (LF)");
            } else {
                editor_set_status(editor, "Unknown fileformat: " + val, true);
            }
        } else if (key == "filetype" || key == "ft") {
            editor.viewport.filetype = detect_filetype("dummy." + val);
            editor_set_status(editor, std::string("filetype=") + filetype_name(editor.viewport.filetype));
        } else if (key == "makeprg") {
            cfg.makeprg = val;
            editor_set_status(editor, "makeprg=" + (val.empty() ? "(auto)" : val));
        } else {
            editor_set_status(editor, "Unknown option: " + key, true);
        }
        return;
    }

    bool enable = true;
    std::string opt = token;
    if (opt.rfind("no", 0) == 0 && opt.size() > 2) {
        enable = false;
        opt = opt.substr(2);
    }

    if (opt == "expandtab" || opt == "et") cfg.expand_tab = enable;
    else if (opt == "autoindent" || opt == "ai") cfg.auto_indent = enable;
    else if (opt == "autopairs" || opt == "ap") cfg.auto_pairs = enable;
    else if (opt == "number" || opt == "nu") cfg.line_numbers = enable;
    else if (opt == "relativenumber" || opt == "rnu") cfg.relative_numbers = enable;
    else if (opt == "syntax" || opt == "syn") cfg.syntax_enabled = enable;
    else if (opt == "hlsearch" || opt == "hls") cfg.highlight_search = enable;
    else if (opt == "ignorecase" || opt == "ic") cfg.ignore_case = enable;
    else if (opt == "clipboard" || opt == "cb") cfg.sync_clipboard = enable;
    else if (opt == "cursorline" || opt == "cul") cfg.cursor_line = enable;
    else {
        editor_set_status(editor, "Unknown option: " + token, true);
        return;
    }

    editor_set_status(editor, (enable ? "" : "no") + opt);
}

bool execute_ex_command_line(editor_t& editor, const std::string& raw_cmd) {
    std::string cmd = trim_ws(raw_cmd);
    if (cmd.empty()) return true;

    // 0. Shell bang command `:!<cmd>`
    if (cmd[0] == '!') {
        std::string shell_cmd = trim_ws(cmd.substr(1));
        if (shell_cmd.empty()) {
            editor_set_status(editor, "Usage: :!<shell command>", true);
        } else {
            editor_run_shell_command(editor, shell_cmd, false);
        }
        return true;
    }

    // 1. Pure line number jump `:<line>`
    if (is_all_digits(cmd)) {
        int line_no = atoi(cmd.c_str());
        int nlines = (int)editor.viewport.buffer.lines.size();
        editor.viewport.cursor_row = std::max(0, std::min(nlines - 1, line_no - 1));
        editor.viewport.cursor_col = 0;
        editor_clamp_cursor(editor);
        editor_update_preferred_col(editor);
        return true;
    }

    // 2. Substitution `:s/...`, `:%s/...`, `:<r1>,<r2>s/...`
    if (cmd[0] == 's' && cmd.size() > 1 && !isalpha((unsigned char)cmd[1])) {
        editor_execute_substitute(editor, cmd.substr(1), editor.viewport.cursor_row, editor.viewport.cursor_row);
        return true;
    }
    if (cmd.rfind("%s", 0) == 0 && cmd.size() > 2 && !isalpha((unsigned char)cmd[2])) {
        int last = (int)editor.viewport.buffer.lines.size() - 1;
        editor_execute_substitute(editor, cmd.substr(2), 0, last);
        return true;
    }
    {
        size_t comma = cmd.find(',');
        if (comma != std::string::npos && isdigit((unsigned char)cmd[0])) {
            std::string left = cmd.substr(0, comma);
            size_t p = comma + 1;
            while (p < cmd.size() && isdigit((unsigned char)cmd[p])) p++;
            std::string right = cmd.substr(comma + 1, p - (comma + 1));
            if (is_all_digits(left) && is_all_digits(right) && p + 1 < cmd.size() && cmd[p] == 's') {
                int r1 = atoi(left.c_str()) - 1;
                int r2 = atoi(right.c_str()) - 1;
                editor_execute_substitute(editor, cmd.substr(p + 1), r1, r2);
                return true;
            }
        }
    }

    // Split command verb and arguments
    std::string main_cmd;
    std::string args;
    size_t sp = cmd.find_first_of(" \t");
    if (sp == std::string::npos) {
        main_cmd = cmd;
    } else {
        main_cmd = cmd.substr(0, sp);
        args = trim_ws(cmd.substr(sp + 1));
    }

    // `:set makeprg=...` may contain spaces after `set makeprg=`
    if (main_cmd == "set" && args.rfind("makeprg=", 0) == 0) {
        apply_set_option(editor, args);
        return true;
    }

    // Quit commands
    if (main_cmd == "q" || main_cmd == "quit") {
        // Close split window first if a split is active
        if (editor.split_layout != SPLIT_NONE) {
            editor_close_active_split(editor);
            return true;
        }
        if (editor.viewport.buffer.modified &&
            editor.viewport.filetype != FT_EXPLORER &&
            editor.viewport.filetype != FT_COMPILER) {
            editor_set_status(editor, "E37: No write since last change (add ! to override)", true);
            return true;
        }
        if (editor.buffers.size() > 1) {
            editor_close_active_buffer(editor, true);
            return true;
        }
        return false;
    }

    if (main_cmd == "q!" || main_cmd == "quit!") {
        if (editor.split_layout != SPLIT_NONE) {
            editor_close_active_split(editor);
            return true;
        }
        if (editor.buffers.size() > 1) {
            editor_close_active_buffer(editor, true);
            return true;
        }
        return false;
    }

    if (main_cmd == "qa" || main_cmd == "qall") {
        if (any_buffer_modified(editor)) {
            editor_set_status(editor, "E37: Unsaved buffers remain (use :qa! to force quit)", true);
            return true;
        }
        return false;
    }

    if (main_cmd == "qa!" || main_cmd == "qall!") {
        return false;
    }

    // Write / Save commands
    if (main_cmd == "w" || main_cmd == "write") {
        save_active_buffer_cmd(editor, args, false);
        return true;
    }
    if (main_cmd == "w!" || main_cmd == "write!") {
        save_active_buffer_cmd(editor, args, true);
        return true;
    }

    if (main_cmd == "wa" || main_cmd == "wall") {
        editor_sync_active_slot(editor);
        int saved_cnt = 0;
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (editor.buffers[i].buffer.modified &&
                !editor.buffers[i].buffer.name.empty() &&
                editor.buffers[i].filetype != FT_EXPLORER &&
                editor.buffers[i].filetype != FT_COMPILER) {
                if (save_file(editor.buffers[i].buffer, editor.buffers[i].buffer.encoding) == 0) {
                    mark_stack_saved(editor.buffers[i].stack);
                    saved_cnt++;
                }
            }
        }
        editor_switch_buffer(editor, editor.active_buffer);
        editor_set_status(editor, std::to_string(saved_cnt) + " buffer(s) written");
        return true;
    }

    if (main_cmd == "wq" || main_cmd == "wq!" || main_cmd == "x") {
        bool force = (main_cmd == "wq!");
        if (!save_active_buffer_cmd(editor, args, force)) {
            return true;
        }
        if (editor.split_layout != SPLIT_NONE) {
            editor_close_active_split(editor);
            return true;
        }
        if (editor.buffers.size() > 1) {
            editor_close_active_buffer(editor, true);
            return true;
        }
        return false;
    }

    if (main_cmd == "wqa" || main_cmd == "xa" || main_cmd == "wqa!") {
        editor_sync_active_slot(editor);
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (editor.buffers[i].buffer.modified &&
                editor.buffers[i].filetype != FT_EXPLORER &&
                editor.buffers[i].filetype != FT_COMPILER) {
                if (editor.buffers[i].buffer.name.empty() ||
                    save_file(editor.buffers[i].buffer, editor.buffers[i].buffer.encoding) != 0) {
                    editor_switch_buffer(editor, (int)i);
                    editor_set_status(editor, "Cannot save buffer " + std::to_string(i + 1), true);
                    return true;
                }
            }
        }
        return false;
    }

    // External file modification check `:checktime`
    if (main_cmd == "checktime" || main_cmd == "check") {
        if (is_buffer_externally_modified(editor.viewport.buffer)) {
            editor_set_status(editor, "Warning: File changed on disk since last read (:e! to reload)", true);
        } else {
            editor_set_status(editor, "File is up to date with disk");
        }
        return true;
    }

    // Window Split commands (`:vs`, `:sp`, `:only`)
    if (main_cmd == "vs" || main_cmd == "vsplit") {
        editor_open_split(editor, SPLIT_VERTICAL, args);
        return true;
    }
    if (main_cmd == "sp" || main_cmd == "split") {
        editor_open_split(editor, SPLIT_HORIZONTAL, args);
        return true;
    }
    if (main_cmd == "only" || main_cmd == "on") {
        editor_close_other_split(editor);
        return true;
    }

    // File Explorer (`:Ex`, `:explore`) and Quick Finder (`:find`)
    if (main_cmd == "Ex" || main_cmd == "explore" || main_cmd == "Explore") {
        std::string target_dir = args;
        if (target_dir.empty()) {
            const std::string& cur_name = editor.viewport.buffer.name;
            size_t sl = cur_name.find_last_of("/\\");
            if (!cur_name.empty() && cur_name[0] != '[' && sl != std::string::npos) {
                target_dir = cur_name.substr(0, sl);
            } else {
                target_dir = ".";
            }
        }
        if (!editor_open_explorer(editor, target_dir)) {
            editor_set_status(editor, "Not a directory: " + target_dir, true);
        }
        return true;
    }

    if (main_cmd == "find" || main_cmd == "f") {
        if (args.empty()) {
            editor_enter_finder(editor);
            return true;
        }
        std::vector<std::string> all_files;
        std::vector<std::string> matches;
        scan_workspace_files(".", all_files, 4000);
        filter_fuzzy_files(all_files, args, matches, 5);
        if (matches.empty()) {
            editor_set_status(editor, "E345: Can't find file \"" + args + "\" in workspace", true);
        } else {
            int idx = editor_open_file(editor, matches[0], NONE);
            if (idx >= 0) editor_switch_buffer(editor, idx);
        }
        return true;
    }

    // Build & Quickfix (`:make`, `:cn`, `:cp`)
    if (main_cmd == "make") {
        std::string base_make = editor.config.makeprg.empty() ? detect_default_makeprg() : editor.config.makeprg;
        std::string full_make = args.empty() ? base_make : (base_make + " " + args);
        editor_run_shell_command(editor, full_make, true);
        return true;
    }
    if (main_cmd == "cn" || main_cmd == "cnext") {
        if (editor.quickfix_list.empty()) {
            editor_set_status(editor, "No quickfix diagnostics", true);
        } else {
            int nxt = (editor.quickfix_index + 1) % (int)editor.quickfix_list.size();
            editor_jump_quickfix(editor, nxt);
        }
        return true;
    }
    if (main_cmd == "cp" || main_cmd == "cprev" || main_cmd == "cprevious") {
        if (editor.quickfix_list.empty()) {
            editor_set_status(editor, "No quickfix diagnostics", true);
        } else {
            int n = (int)editor.quickfix_list.size();
            int prv = (editor.quickfix_index <= 0) ? (n - 1) : (editor.quickfix_index - 1);
            editor_jump_quickfix(editor, prv);
        }
        return true;
    }

    // Buffer open / switch / close commands
    if (main_cmd == "e" || main_cmd == "edit") {
        if (args.empty()) {
            if (editor.viewport.buffer.modified) {
                editor_set_status(editor, "E37: No write since last change (use :e! to reload)", true);
            } else if (!editor.viewport.buffer.name.empty() && editor.viewport.filetype != FT_EXPLORER) {
                editor.viewport.buffer = load_file(editor.viewport.buffer.name, editor.viewport.buffer.encoding);
                editor.stack = init_stack();
                editor_clamp_cursor(editor);
                editor_sync_active_slot(editor);
                editor_set_status(editor, "Reloaded \"" + editor.viewport.buffer.name + "\"");
            }
            return true;
        }
        if (path_is_directory(args)) {
            editor_open_explorer(editor, args);
            return true;
        }
        int idx = editor_open_file(editor, args, NONE);
        if (idx >= 0) {
            editor_switch_buffer(editor, idx);
        }
        return true;
    }

    if (main_cmd == "e!") {
        std::string target = args.empty() ? editor.viewport.buffer.name : args;
        if (target.empty() || editor.viewport.filetype == FT_EXPLORER || editor.viewport.filetype == FT_COMPILER) {
            editor_set_status(editor, "E32: No file name", true);
            return true;
        }
        editor.viewport.buffer = load_file(target, editor.viewport.buffer.encoding);
        editor.viewport.filetype = detect_filetype(target);
        editor.stack = init_stack();
        editor_clamp_cursor(editor);
        editor_sync_active_slot(editor);
        editor_set_status(editor, "Reloaded \"" + target + "\" from disk");
        return true;
    }

    if (main_cmd == "enew") {
        buffer_slot_t slot;
        slot.buffer = create_empty_buffer();
        slot.stack = init_stack();
        slot.filetype = FT_PLAIN;
        slot.explorer_dir = "";
        slot.cursor_row = 0;
        slot.cursor_col = 0;
        slot.preferred_col = 0;
        slot.scroll_offset = 0;
        slot.col_offset = 0;
        slot.is_binary_view = false;
        editor_sync_active_slot(editor);
        editor.buffers.push_back(slot);
        editor_switch_buffer(editor, (int)editor.buffers.size() - 1);
        return true;
    }

    if (main_cmd == "bn" || main_cmd == "bnext") {
        if (!editor.buffers.empty()) {
            int nxt = (editor.active_buffer + 1) % (int)editor.buffers.size();
            editor_switch_buffer(editor, nxt);
        }
        return true;
    }

    if (main_cmd == "bp" || main_cmd == "bprev" || main_cmd == "bprevious") {
        if (!editor.buffers.empty()) {
            int n = (int)editor.buffers.size();
            int prv = (editor.active_buffer - 1 + n) % n;
            editor_switch_buffer(editor, prv);
        }
        return true;
    }

    if (main_cmd == "bd" || main_cmd == "bdelete" || main_cmd == "bd!") {
        bool force = (main_cmd == "bd!");
        editor_close_active_buffer(editor, force);
        return true;
    }

    if (main_cmd == "ls" || main_cmd == "buffers") {
        editor_sync_active_slot(editor);
        std::string list;
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (i > 0) list += "  ";
            bool act = ((int)i == editor.active_buffer);
            std::string nm = editor.buffers[i].buffer.name.empty() ? "[No Name]" : editor.buffers[i].buffer.name;
            if (act) list += "[";
            list += std::to_string(i + 1) + ":" + nm;
            if (editor.buffers[i].buffer.modified) list += "+";
            if (act) list += "]";
        }
        editor_set_status(editor, list);
        return true;
    }

    if (main_cmd == "b" || main_cmd == "hex") {
        if (main_cmd == "hex" || args.empty()) {
            editor.viewport.is_binary_view = true;
            editor_set_status(editor, "Binary hex view (:t to return to text view)");
            return true;
        }
        if (is_all_digits(args)) {
            int idx = atoi(args.c_str()) - 1;
            if (!editor_switch_buffer(editor, idx)) {
                editor_set_status(editor, "Buffer " + args + " does not exist", true);
            }
            return true;
        }
        for (size_t i = 0; i < editor.buffers.size(); i++) {
            if (editor.buffers[i].buffer.name.find(args) != std::string::npos) {
                editor_switch_buffer(editor, (int)i);
                return true;
            }
        }
        editor_set_status(editor, "No matching buffer for: " + args, true);
        return true;
    }

    if (main_cmd == "t" || main_cmd == "text") {
        editor.viewport.is_binary_view = false;
        editor_set_status(editor, "Text view");
        return true;
    }

    if (main_cmd == "noh" || main_cmd == "nohlsearch") {
        editor.search_query.clear();
        return true;
    }

    if (main_cmd == "set") {
        if (args.empty()) {
            char summary[160];
            snprintf(summary, sizeof(summary), "ts=%d %s %s %s %s %s",
                editor.config.tab_size,
                editor.config.expand_tab ? "et" : "noet",
                editor.config.auto_indent ? "ai" : "noai",
                editor.config.auto_pairs ? "autopairs" : "noautopairs",
                editor.config.relative_numbers ? "rnu" : "nornu",
                editor.config.sync_clipboard ? "clipboard" : "noclipboard"
            );
            editor_set_status(editor, summary);
            return true;
        }
        size_t pos = 0;
        while (pos < args.size()) {
            while (pos < args.size() && (args[pos] == ' ' || args[pos] == '\t')) pos++;
            size_t end = pos;
            while (end < args.size() && args[end] != ' ' && args[end] != '\t') end++;
            if (end > pos) {
                apply_set_option(editor, args.substr(pos, end - pos));
            }
            pos = end;
        }
        return true;
    }

    if (main_cmd == "help" || main_cmd == "h") {
        editor_set_status(editor, "ciw/ci\"/da{  .  gcc  Ctrl+P  :Ex  :vs/:sp  Ctrl+W  :make/:cn  :!cmd  :w/:q");
        return true;
    }

    editor_set_status(editor, "Not an editor command: " + cmd, true);
    return true;
}

static void load_wimrc_file(editor_t& editor, const std::string& path) {
    std::ifstream fp(path);
    if (!fp.is_open()) return;

    std::string line;
    while (std::getline(fp, line)) {
        std::string trimmed = trim_ws(line);
        if (trimmed.empty() || trimmed[0] == '#' || trimmed[0] == '"') {
            continue;
        }
        if (trimmed[0] == ':') {
            trimmed.erase(0, 1);
        }
        execute_ex_command_line(editor, trimmed);
    }
    editor.status_message.clear();
    editor.status_is_error = false;
}

void load_wimrc(editor_t& editor) {
    const char* home = getenv("USERPROFILE");
    if (home && *home) {
        load_wimrc_file(editor, std::string(home) + "\\.wimrc");
    }
    load_wimrc_file(editor, ".wimrc");
}
