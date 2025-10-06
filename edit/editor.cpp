#include "editor.h"

#include <conio.h>
#include "../file/file.h"

#define U_ARROW 0x48
#define D_ARROW 0x50
#define L_ARROW 0x4b
#define R_ARROW 0x4d

#define ESCAPE	0x1b
#define BSPACE	0x08
#define DELETE	0x53
#define ENTER	0x0d
#define TABKEY	0x09

#define TABSPACE 0x04

editor_t init_editor(const std::string& filename) {
	editor_t editor;
	
	// Load the file and initialize viewport
	file_buffer_t buffer = load_file(filename);
	editor.viewport = init_viewport(buffer);

	// Set initial editor state
	editor.mode = NORMAL;
	editor.command_buffer = "";

	return editor;
}

bool execute_command(editor_t& editor) {
	std::string cmd = editor.command_buffer.substr(1);

	// Quit
	if (cmd == "q") {
		return false;
	}

	// Save
	else if (cmd == "w") {

		if (save_file(editor.viewport.buffer) == 0) {
			editor.viewport.buffer.modified = false;
		}
		
		editor.mode = NORMAL;
		editor.command_buffer = "";

		return true;
	}

	// Save and quit
	else if (cmd == "wq") {
		if (save_file(editor.viewport.buffer) == 0) {
			editor.viewport.buffer.modified = false;
		}
		return false;
	}

	// Go back to normal mode on unknown command
	editor.mode = NORMAL;
	editor.command_buffer = "";

	return true;
}

void append_newline(editor_t& editor) {
	std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
	editor.viewport.cursor_row++;

	editor.viewport.buffer.lines.insert(
		editor.viewport.buffer.lines.begin() + editor.viewport.cursor_row,
		""
	);
	editor.viewport.cursor_col = 0;
	editor.viewport.buffer.modified = true;
}

void insert_newline(editor_t& editor) {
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

void insert_character(editor_t& editor, int key) {
	std::string& line = editor.viewport.buffer.lines[editor.viewport.cursor_row];
	line.insert(editor.viewport.cursor_col, 1, (char)key);
	editor.viewport.cursor_col++;
	editor.viewport.buffer.modified = true;
}

void handle_normal_mode(editor_t& editor, int key) {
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
		editor.mode = INSERT;
		break;
	}

	// Insert (default)
	case 'a': {
		editor.mode = INSERT;
		break;
	}

	// Insert (at new line)
	case 'o': {
		append_newline(editor);
		editor.mode = INSERT;
		break;
	}

	// Command
	case ':':
		editor.mode = COMMAND;
		editor.command_buffer = ":";
		
		break;
	}
}

void handle_insert_mode(editor_t& editor, int key, bool special_key) {

	switch (key) {
	// Enter normal mode when escape key pressed
	case ESCAPE:
		editor.mode = NORMAL;
		editor.command_buffer = "";
		break;

	// Delete character when backspace pressed
	case BSPACE: {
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
	case DELETE: {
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
	case ENTER: {
		insert_newline(editor);
		break;
	}

	// Add indentation when tab is pressed
	case TABKEY: {
		for (int i = 0; i < TABSPACE; i++)
			insert_character(editor, ' ');

		break;
	}

	// Up arrow (or 'H' if not special)
	case U_ARROW: {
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
	case L_ARROW: {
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
	case R_ARROW: {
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
	case D_ARROW: {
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

			// Add closing for delimeters
			for (int i = 0; i < delimeters_opening.size(); i++) {
				if (key == delimeters_opening[i])
					line.insert(editor.viewport.cursor_col, 1, (char)delimeters_closing[i]);
			}
		}
		break;
	}
	}
}

bool handle_command_mode(editor_t& editor, int key){
	bool status = true;
	
	switch (key) {
	// Escape to enter normal mode
	case ESCAPE:
		editor.mode = NORMAL;
		editor.command_buffer = "";
		
		status = true;
		break;

	// Enter to execute command
	case ENTER:
		status = execute_command(editor);
		break;

	case BSPACE:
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
				case U_ARROW:
					key = 'k';
					break;

				case D_ARROW:
					key = 'j';
					break;

				case L_ARROW:
					key = 'h';
					break;

				case R_ARROW:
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
	restore_console_state(editor.viewport);
	cleanup_viewport(editor.viewport);
}
