#pragma once

#include <vector>
#include <string>

#include "../view/viewport.hpp"

#define MAX_STACK_SIZE 16

// Viewport state to save
typedef struct {
	std::vector<std::string> lines;
	int cursor_row;
	int cursor_col;
} viewport_state_t;

typedef struct {
	int top_index;
	std::vector<viewport_state_t> states;
} undo_stack_t;

// Initialize undo stack
undo_stack_t init_stack();

// Add editor text state
void add_state_to_stack(undo_stack_t& stack, const viewport_t& viewport);

// Restore previous text state
void undo_state_from_stack(undo_stack_t& stack, viewport_t& viewport);