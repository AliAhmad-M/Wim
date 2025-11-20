#include "stack.hpp"

undo_stack_t init_stack() {
	undo_stack_t stack;
	stack.states.reserve(MAX_STACK_SIZE);
	stack.top_index = -1;
	return stack;
}

void add_state_to_stack(undo_stack_t& stack, const viewport_t& viewport) {
	// Save viewport state
	viewport_state_t state;
	state.lines = viewport.buffer.lines;
	state.cursor_row = viewport.cursor_row;
	state.cursor_col = viewport.cursor_col;

	stack.states.push_back(state);
	stack.top_index++;

	if (stack.top_index > MAX_STACK_SIZE) {
		stack.states.erase(stack.states.begin());
		stack.top_index = MAX_STACK_SIZE;
	}
}

void undo_state_from_stack(undo_stack_t& stack, viewport_t& viewport) {
	// Return if stack is empty
	if (stack.top_index == -1) return;
	
	// Restore state
	viewport.cursor_row = stack.states[stack.top_index].cursor_row;
	viewport.cursor_col = stack.states[stack.top_index].cursor_col;
	viewport.buffer.lines = stack.states[stack.top_index].lines;

	// Pop from stack
	stack.states.pop_back();
	stack.top_index--;
}

