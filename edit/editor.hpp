#pragma once

#include <stdbool.h>
#include <string>
#include <vector>

#include "../common/config.hpp"
#include "../common/input.hpp"
#include "../undo/stack.hpp"
#include "../view/viewport.hpp"
#include "shell.hpp"

// Keep mode enum values aligned with VIEW_MODE_* in viewport.cpp
typedef enum {
    NORMAL = 0,
    INSERT = 1,
    COMMAND = 2,
    VISUAL = 3,
    VISUAL_LINE = 4,
    SEARCH_FWD = 5,
    SEARCH_BWD = 6,
    FINDER = 7
} editor_mode_t;

// Keep split enum values aligned with VIEW_SPLIT_* in viewport.cpp
typedef enum {
    SPLIT_NONE = 0,
    SPLIT_VERTICAL = 1,
    SPLIT_HORIZONTAL = 2
} split_layout_t;

// Per-file state stored for open buffers
typedef struct {
    file_buffer_t buffer;
    undo_stack_t stack;
    filetype_t filetype;
    std::string explorer_dir;
    int cursor_row;
    int cursor_col;
    int preferred_col;
    int scroll_offset;
    int col_offset;
    bool is_binary_view;
} buffer_slot_t;

// Inactive split pane view state
typedef struct {
    int buffer_index;
    int cursor_row;
    int cursor_col;
    int preferred_col;
    int scroll_offset;
    int col_offset;
    bool is_binary_view;
} pane_state_t;

typedef struct {
    viewport_t viewport;                // Active pane viewport & active buffer
    undo_stack_t stack;                 // Active buffer undo/redo stack
    editor_config_t config;             // Runtime configuration (:set / .wimrc)
    editor_mode_t mode;                 // Current modal state

    // Multi-buffer table
    std::vector<buffer_slot_t> buffers;
    int active_buffer;
    std::string active_explorer_dir;

    // Split window state
    split_layout_t split_layout;
    int active_pane_index;              // 0 = left/top, 1 = right/bottom
    int split_percent;                  // 20..80 (default 50)
    pane_state_t inactive_pane;

    // Command / search / finder prompt & transient status messages
    std::string command_buffer;
    std::string status_message;
    bool status_is_error;

    // Command & search histories (`Up` / `Down` in prompts)
    std::vector<std::string> cmd_history;
    std::vector<std::string> search_history;
    int history_index;
    std::string history_draft;

    // Ctrl+P fuzzy file finder state
    std::vector<std::string> finder_all_files;
    std::vector<std::string> finder_matches;
    int finder_selected;

    // Quickfix diagnostics list from `:make`
    std::vector<quickfix_item_t> quickfix_list;
    int quickfix_index;

    // Numeric count, operator-pending & text-object state (e.g. 3ciw, da", gcc, dgg, Ctrl+W)
    int count_prefix;
    int op_count;
    char pending_op;                    // 0, 'd', 'c', 'y', '>', '<', 'g', 'r', 'C' (gc), 'W' (Ctrl+W)
    char pending_textobj;               // 0, 'i', 'a'
    bool pending_g_motion;              // true when waiting for second 'g' in dgg / ygg / cgg

    // Dot-repeat (`.`) keystroke recorder
    std::vector<input_event_t> rec_buffer;
    std::vector<input_event_t> last_change_events;
    bool rec_in_insert;
    bool replaying_dot;

    // Visual selection anchor
    int sel_anchor_row;
    int sel_anchor_col;

    // Search state
    std::string search_query;
    bool search_forward_dir;

    // Mouse drag tracking
    bool mouse_dragging;
} editor_t;

// Single-file or empty-buffer initialization
editor_t init_editor(const std::string& filename, encoding_flag_t eflag, bool is_binary_view);

// Multi-file CLI initialization
editor_t init_editor_files(const std::vector<std::string>& filenames, encoding_flag_t eflag, bool is_binary_view);

// Main editor event loop
void editor_update(editor_t& editor);

// Dispatch a single key or mouse event through the modal engine
bool editor_dispatch_key_event(editor_t& editor, const input_event_t& evt);
bool editor_dispatch_event(editor_t& editor, const input_event_t& evt);

// Cleanup console & buffers
void cleanup_editor(editor_t& editor);

// Shared helpers
void editor_set_status(editor_t& editor, const std::string& msg, bool is_error = false);
void editor_save_undo(editor_t& editor);
void editor_clamp_cursor(editor_t& editor);
void editor_update_preferred_col(editor_t& editor);
void editor_clear_pending(editor_t& editor);

// Multi-buffer, explorer, split, and shell/build management
void editor_sync_active_slot(editor_t& editor);
bool editor_switch_buffer(editor_t& editor, int target_index);
int editor_open_file(editor_t& editor, const std::string& filename, encoding_flag_t eflag = NONE);
bool editor_open_explorer(editor_t& editor, const std::string& dir_path);
void editor_enter_finder(editor_t& editor);
bool editor_close_active_buffer(editor_t& editor, bool force);

// Split pane helpers
void editor_open_split(editor_t& editor, split_layout_t layout, const std::string& filename = "");
void editor_toggle_split_focus(editor_t& editor);
void editor_focus_split_slot(editor_t& editor, int slot_index);
bool editor_close_active_split(editor_t& editor);
void editor_close_other_split(editor_t& editor);

// Shell & quickfix helpers
void editor_run_shell_command(editor_t& editor, const std::string& cmd, bool is_make);
bool editor_jump_quickfix(editor_t& editor, int index);