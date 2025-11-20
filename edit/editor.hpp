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
	RLE,
	HFM
} encoding_flag_t;

typedef struct {
	viewport_t viewport;
	editor_mode_t mode;

	undo_stack_t stack;

	std::string command_buffer;
} editor_t;

const std::string delimeters_opening = "([{'`\"";
const std::string delimeters_closing = ")]}'`\"";

editor_t init_editor(const std::string& filename, encoding_flag_t eflag, bool is_binary_view);

// Command execution
bool execute_command(editor_t& editor);

// Append a new line after current line
void append_newline(editor_t& editor);

// Insert a new line character at cursor position
void insert_newline(editor_t& editor);

// Character input
void insert_character(editor_t& editor, int key);

void handle_normal_mode(editor_t& editor, int key);
void handle_insert_mode(editor_t& editor, int key, bool special_key);
bool handle_command_mode(editor_t& editor, int key);

// Main editor loop
void editor_update(editor_t& editor);

void cleanup_editor(editor_t& editor);