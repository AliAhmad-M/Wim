#include "editor.hpp"

#include <conio.h>

#include "../file/buffer.hpp"
#include "../file/rle.hpp"

#define KEY_U_ARROW 0x48
#define KEY_D_ARROW 0x50
#define KEY_L_ARROW 0x4b
#define KEY_R_ARROW 0x4d

#define KEY_ESCAPE	0x1b
#define KEY_BSPACE	0x08
#define KEY_DELETE	0x53
#define KEY_ENTER	0x0d
#define KEY_TAB		0x09

#define TABSPACE 0x04

// Define delimeters
static const std::string delimeters_opening = "([{'`\"";
static const std::string delimeters_closing = ")]}'`\"";
static bool auto_close_delimeters = false;

editor_t init_editor(const std::string& filename, encoding_flag_t eflag, bool is_binary_view) {
	editor_t editor;

	// Load the file and initialize viewport
	file_buffer_t buffer = load_file(filename);

	switch (eflag) {
	case RLE:
		for (size_t i = 0; i < buffer.lines.size(); i++) {
			std::string decoded;
			rle_decode(buffer.lines[i], decoded);
			buffer.lines[i] = decoded;
		}
		break;

	default: {
		break;
	}
	}

	// Initialize viewport
	editor.viewport = init_viewport(buffer);
	editor.viewport.is_binary_view = is_binary_view;

	// Initialize undo stack
	editor.stack = init_stack();

	// Set initial editor state
	editor.mode = NORMAL;
	editor.command_buffer = "";

	return editor;
}

// Commands parsing and execution
bool execute_command(editor_t& editor)
{
	std::string cmd = editor.command_buffer.substr(1);
	std::string main_cmd;
	std::string args_str;

	// Separate command and flags manually
	size_t space_pos = cmd.find(' ');
	if (space_pos != std::string::npos) {
		main_cmd = cmd.substr(0, space_pos);
		args_str = cmd.substr(space_pos + 1);
	}
	else {
		main_cmd = cmd;
	}

	// Trim possible spaces
	while (!args_str.empty() && args_str[0] == ' ')
		args_str.erase(0, 1);

	// Quit
	if (main_cmd == "q") return false;

	// Save or Save and Quit
	else if (main_cmd == "w" || main_cmd == "wq") {
		// Encoding flags for saving
		encoding_flag_t eflag = NONE;
		if (strcmp(args_str.c_str(), "-rle") == 0)
			eflag = RLE;

		// Save the file
		if (save_file(editor.viewport.buffer, eflag) == 0)
			editor.viewport.buffer.modified = false;

		// Save and quit
		if (main_cmd == "wq")
			return false;

		editor.mode = NORMAL;
		editor.command_buffer = "";
		return true;
	}

	// Toggle editor view
	else if (main_cmd == "b" || main_cmd == "t") {
		if (main_cmd == "b") {
			// Binary view
			editor.viewport.is_binary_view = true;
		} else {
			// Text view
			editor.viewport.is_binary_view = false;
		}
			
		editor.mode = NORMAL;
		editor.command_buffer = "";
		return true;
	}

	// Unknown command, go back to normal mode
	editor.mode = NORMAL;
	editor.command_buffer = "";
	return true;
}

// Append newline after the current line
static void append_newline(editor_t& editor) {
	std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
	editor.viewport.cursor_row++;

	editor.viewport.buffer.lines.insert(
		editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row,
		""
	);
	editor.viewport.cursor_col = 0;
	editor.viewport.buffer.modified = true;
}

// Insert newline at the cursor position
static void insert_newline(editor_t& editor) {
	std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
	std::string remainder = line.substr(editor.viewport.cursor_col);
	line = line.substr(0, editor.viewport.cursor_col);

	editor.viewport.cursor_row++;
	editor.viewport.buffer.lines.insert(
		editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row,
		remainder
	);
	editor.viewport.cursor_col = 0;
	editor.viewport.buffer.modified = true;
}

// Character input at the cursor position
static void insert_character(editor_t& editor, int key) {
	std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
	line.insert(editor.viewport.cursor_col, 1, (char)key);
	editor.viewport.cursor_col++;
	editor.viewport.buffer.modified = true;
}

// Normal mode execution
static void handle_normal_mode(editor_t& editor, int key) {
	switch (key) {
	// Movement - left (h), down (j), up (k), right (l)
	// Left
	case 'h': {
		// Move back one column
		if (editor.viewport.cursor_col > 0)
			editor.viewport.cursor_col--;

		break;
	}
	// Right
	case 'l': {
		// Move forward one column
		if (editor.viewport.cursor_row < editor.viewport.buffer.lines.size()) {
			int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();

			if (editor.viewport.cursor_col < line_length)
				editor.viewport.cursor_col++;
		}

		break;
	}
	// Down
	case 'j': {
		// Move down one row
		if (editor.viewport.cursor_row < editor.viewport.buffer.lines.size() - 1) {
			editor.viewport.cursor_row++;
			int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();

			if (editor.viewport.cursor_col > line_length)
				editor.viewport.cursor_col = line_length;

		}
		break;
	}
	// Up
	case 'k': {
		// Move up one row
		if (editor.viewport.cursor_row > 0) {
			editor.viewport.cursor_row--;
			int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();

			if (editor.viewport.cursor_col > line_length)
				editor.viewport.cursor_col = line_length;
		}
		break;
	}

	// Move to a different editor mode (insert, command)
	// Insert (default)
	case 'i': {
		if (!editor.viewport.is_binary_view) {
			editor.mode = INSERT;
			add_state_to_stack(editor.stack, editor.viewport);
		}
		break;
	}

	// Insert (default)
	case 'a': {
		if (!editor.viewport.is_binary_view) {
			editor.mode = INSERT;
			add_state_to_stack(editor.stack, editor.viewport);
		} 
		break;
	}

	// Insert (at new line)
	case 'o': {
		if (!editor.viewport.is_binary_view) {
			append_newline(editor);
			editor.mode = INSERT;
			add_state_to_stack(editor.stack, editor.viewport);
		}
		break;
	}

	// Undo to previous state
	case 'u': {
		if (!editor.viewport.is_binary_view) 
			undo_state_from_stack(editor.stack, editor.viewport);

		break;
	}

	// Command
	case ':':
		editor.mode = COMMAND;
		editor.command_buffer = ":";
		
		break;
	}
}

// Insert mode execution
static void handle_insert_mode(editor_t& editor, int key, bool special_key) {

	switch (key) {
	// Enter normal mode when escape key pressed
	case KEY_ESCAPE:
		editor.mode = NORMAL;
		editor.command_buffer = "";
		break;

	// Delete character when backspace pressed
	case KEY_BSPACE: {
		if (editor.viewport.cursor_col > 0) {
			std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
			line.erase(editor.viewport.cursor_col - 1, 1);
			editor.viewport.cursor_col--;
			editor.viewport.buffer.modified = true;
		}
		// Join with previous line if needed
		else if (editor.viewport.cursor_row > 0) {
			std::string current_line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
			editor.viewport.buffer.lines.erase(
				editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row
			);
			editor.viewport.cursor_row--;
			editor.viewport.cursor_col = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();
			editor.viewport.buffer.lines[editor.viewport.cursor_row] += current_line;
			editor.viewport.buffer.modified = true;
		}
		break;
	}

	// Delete character when delete key pressed
	case KEY_DELETE: {
		if (special_key) {
			std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];

			// Delete character at cursor position
			if (editor.viewport.cursor_col < (int)line.length()) {
				line.erase(editor.viewport.cursor_col, 1);
				editor.viewport.buffer.modified = true;
			}
			// Join with next line if at end of current line
			else if (editor.viewport.cursor_row < (int)editor.viewport.buffer.lines.size() - 1) {
				std::string next_line = editor.viewport.buffer.lines[editor.viewport.cursor_row + 1];
				editor.viewport.buffer.lines.erase(
					editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row + 1
				);
				line += next_line;
				editor.viewport.buffer.modified = true;
			}
		}
		else {
			insert_character(editor, key);
		}
		break;
	}

	// Add a newline when enter is pressed
	case KEY_ENTER: {
		insert_newline(editor);
		break;
	}

	// Add indentation when tab is pressed
	case KEY_TAB: {
		for (int i = 0; i < TABSPACE; i++)
			insert_character(editor, ' ');

		break;
	}

	// Up arrow (or 'H' if not special)
	case KEY_U_ARROW: {
		if (special_key) {
			if (editor.viewport.cursor_row > 0) {
				editor.viewport.cursor_row--;
				int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();
				if (editor.viewport.cursor_col > line_length)
					editor.viewport.cursor_col = line_length;
			}
		} else {
			// Insert 'H' character
			insert_character(editor, key);
		}
		break;
	}

	// Left arrow (or 'K' if not special)
	case KEY_L_ARROW: {
		if (special_key) {
			if (editor.viewport.cursor_col > 0)
				editor.viewport.cursor_col--;
		} else {
			// Insert 'K' character
			insert_character(editor, key);
		}
		break;
	}

	// Right arrow (or 'M' if not special)
	case KEY_R_ARROW: {
		if (special_key) {
			if (editor.viewport.cursor_row < editor.viewport.buffer.lines.size()) {
				int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();
				if (editor.viewport.cursor_col < line_length)
					editor.viewport.cursor_col++;
			}
		} else {
			// Insert 'M' character
			insert_character(editor, key);

		}
		break;
	}

	// Down arrow (or 'P' if not special)
	case KEY_D_ARROW: {
		if (special_key) {
			if (editor.viewport.cursor_row < editor.viewport.buffer.lines.size() - 1) {
				editor.viewport.cursor_row++;
				int line_length = (int)editor.viewport.buffer.lines[editor.viewport.cursor_row].length();
				if (editor.viewport.cursor_col > line_length)
					editor.viewport.cursor_col = line_length;
			}
		} else {
			// Insert 'P' character
			insert_character(editor, key);
		}
		break;
	}

	// Printable ASCII
	default: {
		if (key >= 32 && key <= 126) {
			insert_character(editor, key);
			std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];

			// Add closing delimeters
			if (auto_close_delimeters) {
				for (int i = 0; i < delimeters_opening.size(); i++) {
					if (key == delimeters_opening[i])
						line.insert(editor.viewport.cursor_col, 1, (char)delimeters_closing[i]);
				}
			}
		}
		break;
	}
	}
}

// Command mode execution
static bool handle_command_mode(editor_t& editor, int key){
	bool status = true;
	
	switch (key) {
	// Escape to enter normal mode
	case KEY_ESCAPE:
		editor.mode = NORMAL;
		editor.command_buffer = "";
		
		status = true;
		break;

	// Enter to execute command
	case KEY_ENTER:
		status = execute_command(editor);
		break;

	case KEY_BSPACE:
		if (editor.command_buffer.length() > 1) {
			editor.command_buffer.pop_back();
		}
		else {
			editor.mode = NORMAL;
			editor.command_buffer = "";
		}

		status = true;
		break;

	// Printable ASCII
	default:
		if (key >= 32 && key <= 126) {
			editor.command_buffer += (char)key;
		}
	}

	return status;
}

void editor_update(editor_t& editor) {
	bool running = true;

	while (running) {
		render_viewport(editor.viewport, (int)editor.mode, editor.command_buffer);
		
		// Read key input
		int key = _getch();
		bool special_key = false;
		
		// Special keys
		if (key == 0 || key == 224) {
			// Set flag
			special_key = true;
			
			// Read second byte
			key = _getch();
			
			if (editor.mode == NORMAL) {
				switch (key) {
				case KEY_U_ARROW:
					key = 'k';
					break;

				case KEY_D_ARROW:
					key = 'j';
					break;

				case KEY_L_ARROW:
					key = 'h';
					break;

				case KEY_R_ARROW:
					key = 'l';
					break;

				default:
					break;
				}
			}
		}

		// Handle editor modes
		switch (editor.mode) {
		case NORMAL:
			handle_normal_mode(editor, key);
			break;

		case INSERT:
			handle_insert_mode(editor, key, special_key);
			break;

		case COMMAND:
			running = handle_command_mode(editor, key);
			break;

		default:
			running = false;
			break;
		}
	}
}

void cleanup_editor(editor_t& editor) {
	cleanup_viewport(editor.viewport);
}
