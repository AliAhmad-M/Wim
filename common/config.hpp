#pragma once

#include <string>

typedef struct {
    int tab_size;
    bool expand_tab;
    bool auto_indent;
    bool auto_pairs;
    bool line_numbers;
    bool relative_numbers;
    bool syntax_enabled;
    bool highlight_search;
    bool ignore_case;
    bool sync_clipboard;
    bool cursor_line;
    std::string makeprg;
} editor_config_t;

inline editor_config_t init_default_config() {
    editor_config_t cfg;
    cfg.tab_size = 4;
    cfg.expand_tab = true;
    cfg.auto_indent = true;
    cfg.auto_pairs = true;
    cfg.line_numbers = true;
    cfg.relative_numbers = false;
    cfg.syntax_enabled = true;
    cfg.highlight_search = true;
    cfg.ignore_case = false;
    cfg.sync_clipboard = true;
    cfg.cursor_line = true;
    cfg.makeprg = "";
    return cfg;
}
