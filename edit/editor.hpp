#pragma once

#include <stdbool.h>
#include <string>

#include "../view/viewport.hpp"
#include "../undo/stack.hpp"

typedef enum {
	NORMAL,
	INSERT,
	COMMAND
} editor_mode_t;

typedef enum {
	NONE,
	RLE
} encoding_flag_t;

typedef struct {
	viewport_t viewport;		// Editor viewport
	undo_stack_t stack;			// Undo stack
	editor_mode_t mode;			// Current editor mode
	std::string command_buffer;	// Command mode buffer
} editor_t;

// Editor initialization
editor_t init_editor(const std::string& filename, encoding_flag_t eflag, bool is_binary_view);

// Main editor update loop
void editor_update(editor_t& editor);

// Cleanup
void cleanup_editor(editor_t& editor);