#pragma once

#include <vector>
#include <string>

#include "../file/buffer.hpp"

#define MAX_STACK_SIZE 128

// Snapshot of buffer lines and cursor position
typedef struct {
    std::vector<std::string> lines;
    int cursor_row;
    int cursor_col;
    int state_id;
} editor_state_t;

typedef struct {
    std::vector<editor_state_t> undo_states;
    std::vector<editor_state_t> redo_states;
    int current_state_id;
    int saved_state_id;
    int next_state_id;
} undo_stack_t;

// Initialize undo/redo stack
undo_stack_t init_stack();

// Save state prior to a buffer mutation
void push_undo_state(undo_stack_t& stack, const file_buffer_t& buffer, int cursor_row, int cursor_col);

// Undo to previous state; returns true if undone
bool undo_state(undo_stack_t& stack, file_buffer_t& buffer, int& cursor_row, int& cursor_col);

// Redo to next state; returns true if redone
bool redo_state(undo_stack_t& stack, file_buffer_t& buffer, int& cursor_row, int& cursor_col);

// Record that the current state has been written to disk
void mark_stack_saved(undo_stack_t& stack);