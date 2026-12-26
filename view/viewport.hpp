#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <string>
#include <vector>

#include "../common/config.hpp"
#include "../file/buffer.hpp"
#include "syntax.hpp"

typedef struct {
    CHAR_INFO* buffer;
    COORD buffer_size;
    SMALL_RECT window;
    COORD cursor_pos;
    DWORD out_mode;
    bool vt_enabled;
} console_state_t;

typedef struct {
    std::string label;
    bool modified;
    int start_x;
    int end_x;
} tab_item_t;

// Bounding box of a rendered pane (0 = primary/active or left/top, 1 = right/bottom)
typedef struct {
    int x;
    int y;
    int width;
    int height;
    int content_height;
    int gutter_width;
    int scroll_offset;
    int col_offset;
} pane_rect_t;

// Read-only snapshot of an inactive split pane passed to renderer
typedef struct {
    const file_buffer_t* buffer;
    filetype_t filetype;
    int cursor_row;
    int cursor_col;
    int scroll_offset;
    int col_offset;
    bool is_binary_view;
} secondary_pane_view_t;

typedef struct {
    // Console dimensions
    int width;
    int height;

    // Layout metrics computed each frame (used for mouse hit-testing)
    int text_start_row;
    int content_height;
    int gutter_width;
    int rendered_pane_count;
    int active_pane_slot;
    pane_rect_t pane_rects[2];
    std::vector<tab_item_t> rendered_tabs;

    // Active pane cursor & scroll properties
    int cursor_row;
    int cursor_col;
    int preferred_col;
    int scroll_offset;
    int col_offset;

    // Active file buffer & syntax type
    file_buffer_t buffer;
    filetype_t filetype;

    // View flags
    bool is_binary_view;

    // Cached multiline syntax states
    std::vector<uint8_t> line_states;

    // Saved console state
    console_state_t original_state;
} viewport_t;

typedef struct {
    int mode;
    const editor_config_t* config;
    std::string command_buffer;
    std::string status_message;
    bool status_is_error;
    std::string pending_keys;

    // Visual selection (applies to active pane)
    bool has_selection;
    bool selection_linewise;
    int sel_start_row;
    int sel_start_col;

    // Search highlight
    std::string search_query;

    // Open buffer tabs
    std::vector<tab_item_t> tabs;
    int active_tab;

    // Split window state (0 = single, 1 = vertical, 2 = horizontal)
    int split_mode;
    int active_pane_index;
    int split_percent;
    secondary_pane_view_t secondary_pane;

    // Ctrl+P fuzzy file finder popup items
    std::vector<std::string> finder_items;
    int finder_selected;
} render_context_t;

// UTF-8 & tab-aware byte column -> visual column conversion
int byte_col_to_visual_col(const std::string& line, int byte_col, int tab_size);

// UTF-8 & tab-aware visual column -> byte column conversion
int visual_col_to_byte_col(const std::string& line, int target_vcol, int tab_size);

// Refresh console width & height dynamically
void refresh_viewport_dimensions(viewport_t& viewport);

// Viewport initialization
viewport_t init_viewport(const file_buffer_t& buffer);

// Render entire frame (single or split panes + tabs + status/popup) flicker-free
void render_viewport(viewport_t& viewport, render_context_t& ctx);

// Cleanup and restore console
void cleanup_viewport(viewport_t& viewport);