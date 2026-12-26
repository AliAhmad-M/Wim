#include "stack.hpp"

undo_stack_t init_stack() {
    undo_stack_t stack;
    stack.undo_states.reserve(32);
    stack.redo_states.reserve(32);
    stack.current_state_id = 0;
    stack.saved_state_id = 0;
    stack.next_state_id = 1;
    return stack;
}

void push_undo_state(undo_stack_t& stack, const file_buffer_t& buffer, int cursor_row, int cursor_col) {
    editor_state_t state;
    state.lines = buffer.lines;
    state.cursor_row = cursor_row;
    state.cursor_col = cursor_col;
    state.state_id = stack.current_state_id;

    if ((int)stack.undo_states.size() >= MAX_STACK_SIZE) {
        stack.undo_states.erase(stack.undo_states.begin());
    }

    stack.undo_states.push_back(state);
    stack.redo_states.clear();
    stack.current_state_id = stack.next_state_id++;
}

bool undo_state(undo_stack_t& stack, file_buffer_t& buffer, int& cursor_row, int& cursor_col) {
    if (stack.undo_states.empty()) {
        return false;
    }

    editor_state_t redo_snap;
    redo_snap.lines = buffer.lines;
    redo_snap.cursor_row = cursor_row;
    redo_snap.cursor_col = cursor_col;
    redo_snap.state_id = stack.current_state_id;
    stack.redo_states.push_back(redo_snap);

    const editor_state_t& prev = stack.undo_states.back();
    buffer.lines = prev.lines;
    cursor_row = prev.cursor_row;
    cursor_col = prev.cursor_col;
    stack.current_state_id = prev.state_id;
    stack.undo_states.pop_back();

    buffer.modified = (stack.current_state_id != stack.saved_state_id);
    return true;
}

bool redo_state(undo_stack_t& stack, file_buffer_t& buffer, int& cursor_row, int& cursor_col) {
    if (stack.redo_states.empty()) {
        return false;
    }

    editor_state_t undo_snap;
    undo_snap.lines = buffer.lines;
    undo_snap.cursor_row = cursor_row;
    undo_snap.cursor_col = cursor_col;
    undo_snap.state_id = stack.current_state_id;
    stack.undo_states.push_back(undo_snap);

    const editor_state_t& next = stack.redo_states.back();
    buffer.lines = next.lines;
    cursor_row = next.cursor_row;
    cursor_col = next.cursor_col;
    stack.current_state_id = next.state_id;
    stack.redo_states.pop_back();

    buffer.modified = (stack.current_state_id != stack.saved_state_id);
    return true;
}

void mark_stack_saved(undo_stack_t& stack) {
    stack.saved_state_id = stack.current_state_id;
}
