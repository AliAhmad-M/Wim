#include "viewport.hpp"

#include <iostream>
#include "../common/color.hpp"

#define EDITOR_NORMAL_MODE 0
#define EDITOR_INSERT_MODE 1
#define EDITOR_COMMAND_MODE 2

#define PADDING_STATUS_BAR 8
#define PADDING_BINARY_VIEW 4

// Save console state when opening file
static void save_console_state(viewport_t& viewport) {
    HANDLE h_console = GetStdHandle(STD_OUTPUT_HANDLE);
    CONSOLE_SCREEN_BUFFER_INFO csbi;

    if (!GetConsoleScreenBufferInfo(h_console, &csbi)) {
        return;
    }

    // Save cursor position
    viewport.original_state.cursor_pos = csbi.dwCursorPosition;

    // Save window dimensions
    viewport.original_state.window = csbi.srWindow;

    // Calculate buffer size
    viewport.original_state.buffer_size.X = csbi.dwSize.X;
    viewport.original_state.buffer_size.Y = csbi.dwSize.Y;

    // Allocate buffer for screen contents
    DWORD buffer_size = viewport.original_state.buffer_size.X * viewport.original_state.buffer_size.Y;
    viewport.original_state.buffer = new CHAR_INFO[buffer_size];

    // Read entire console buffer
    COORD buffer_coord = { 0, 0 };
    SMALL_RECT read_region = {
        0, 0,
        (SHORT)(viewport.original_state.buffer_size.X - 1),
        (SHORT)(viewport.original_state.buffer_size.Y - 1)
    };

    if (!ReadConsoleOutput(h_console, viewport.original_state.buffer,
        viewport.original_state.buffer_size, buffer_coord, &read_region)) {
        // Failed to read, clean up
        delete[] viewport.original_state.buffer;
        viewport.original_state.buffer = nullptr;
    }
}

// Scroll the viewport
static void update_scroll(viewport_t& viewport) {
    int content_height = viewport.height - 2;

    // Scroll down if cursor is below the visible area
    if (viewport.cursor_row >= viewport.scroll_offset + content_height) {
        viewport.scroll_offset = viewport.cursor_row - content_height + 1;
    }

    // Scroll up if cursor is above the visible area
    if (viewport.cursor_row < viewport.scroll_offset) {
        viewport.scroll_offset = viewport.cursor_row;
    }
}

// Color highlighting for text
static std::string highlight_line(const std::string& line) {
    // C++ keywords to highlight
    static const std::vector<std::string> keywords = {
        "auto", "break", "case", "catch", "class", "const", "continue",
        "default", "delete", "do", "else", "enum", "explicit", "extern",
        "false", "for", "friend", "goto", "if", "inline", "namespace",
        "new", "nullptr", "operator", "private", "protected", "public",
        "return", "sizeof", "static", "struct", "switch", "template",
        "this", "throw", "true", "try", "typedef", "typename", "union",
        "using", "virtual", "void", "while",

        // Common types
        "int", "char", "bool", "float", "double", "long", "short",
        "unsigned", "signed", "size_t", "string", "std"
    };

    std::string result;
    size_t i = 0;
    size_t len = line.size();

    // Handle preprocessor directives
    {
        size_t start = 0;
        while (start < len && (line[start] == ' ' || line[start] == '\t'))
            start++;
        if (start < len && line[start] == '#') {
            // Find the directive word end
            size_t dir_end = start + 1;
            while (dir_end < len && isalpha(line[dir_end])) dir_end++;
            std::string directive = line.substr(start, dir_end - start);

            result += line.substr(0, start); // leading whitespace
            result += MAG;
            result += directive;
            result += CRESET;
            i = dir_end;

            // For #include, color the <...> or "..." specially after
            if (directive == "#include") {
                // Skip whitespace
                while (i < len && line[i] == ' ') { result += line[i++]; }

                if (i < len && line[i] == '<') {
                    size_t close = line.find('>', i);
                    if (close != std::string::npos) {
                        result += GRN;
                        result += line.substr(i, close - i + 1);
                        result += CRESET;
                        i = close + 1;
                    }
                }
                else if (i < len && line[i] == '"') {
                    size_t close = line.find('"', i + 1);
                    if (close != std::string::npos) {
                        result += YEL;
                        result += line.substr(i, close - i + 1);
                        result += CRESET;
                        i = close + 1;
                    }
                }
            }
            // Append rest of line
            result += WHT;
            result += line.substr(i);
            result += CRESET;
            return result;
        }
    }

    // Character by character scan
    while (i < len) {
        // Line comment
        if (i + 1 < len && line[i] == '/' && line[i + 1] == '/') {
            result += GRN;
            result += line.substr(i);
            result += CRESET;
            return result;
        }

        // String literal
        if (line[i] == '"') {
            result += YEL;
            result += line[i++];
            while (i < len) {
                result += line[i];
                if (line[i] == '\\' && i + 1 < len) {
                    result += line[++i]; // escaped char
                }
                else if (line[i] == '"') {
                    i++;
                    break;
                }
                i++;
            }
            result += CRESET;
            continue;
        }

        // Char literal
        if (line[i] == '\'') {
            result += YEL;
            result += line[i++];
            while (i < len) {
                result += line[i];
                if (line[i] == '\\' && i + 1 < len) {
                    result += line[++i];
                }
                else if (line[i] == '\'') {
                    i++;
                    break;
                }
                i++;
            }
            result += CRESET;
            continue;
        }

        // Number literal
        if (isdigit(line[i]) || (line[i] == '.' && i + 1 < len && isdigit(line[i + 1]))) {
            result += CYN;
            while (i < len && (isalnum(line[i]) || line[i] == '.' || line[i] == 'x' || line[i] == 'X'))
                result += line[i++];
            result += CRESET;
            continue;
        }

        // Keyword or identifier
        if (isalpha(line[i]) || line[i] == '_') {
            size_t start = i;
            while (i < len && (isalnum(line[i]) || line[i] == '_')) i++;
            std::string word = line.substr(start, i - start);

            bool is_keyword = std::find(keywords.begin(), keywords.end(), word) != keywords.end();
            if (is_keyword) {
                result += BLU;
                result += word;
                result += CRESET;
            }
            else {
                result += word;
            }
            continue;
        }

        // Default: plain character
        result += line[i++];
    }

    return result;
}

// Clear the screen when opening file
static void clear_screen() {
    // Get console properties
    HANDLE h_console = GetStdHandle(STD_OUTPUT_HANDLE);
    COORD screen_coords = { 0, 0 };
    DWORD chars_written;
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    DWORD console_size;

    GetConsoleScreenBufferInfo(h_console, &csbi);
    console_size = csbi.dwSize.X * csbi.dwSize.Y;

    // Clear console screen
    FillConsoleOutputCharacter(h_console, ' ', console_size, screen_coords, &chars_written);
    GetConsoleScreenBufferInfo(h_console, &csbi);
    FillConsoleOutputAttribute(h_console, csbi.wAttributes, console_size, screen_coords, &chars_written);
    SetConsoleCursorPosition(h_console, screen_coords);
}

viewport_t init_viewport(const file_buffer_t& buffer) {
    // Get console width and height
    CONSOLE_SCREEN_BUFFER_INFO csbi;
    GetConsoleScreenBufferInfo(GetStdHandle(STD_OUTPUT_HANDLE), &csbi);
    int width = csbi.srWindow.Right - csbi.srWindow.Left + 1;
    int height = csbi.srWindow.Bottom - csbi.srWindow.Top + 1;

    // Create viewport
    viewport_t viewport;
    viewport.width = width;
    viewport.height = height;
    viewport.buffer = buffer;
    viewport.cursor_row = 0;
    viewport.cursor_col = 0;
    viewport.scroll_offset = 0;

    // Initialize console state
    viewport.original_state.buffer = nullptr;
    viewport.original_state.buffer_size.X = 0;
    viewport.original_state.buffer_size.Y = 0;

    // Save the current console state
    save_console_state(viewport);

    return viewport;
}

// Restore console state when exiting
static void restore_console_state(const viewport_t& viewport) {
    // No saved state
    if (viewport.original_state.buffer == nullptr) {
        clear_screen();
        return;
    }

    HANDLE h_console = GetStdHandle(STD_OUTPUT_HANDLE);

    // Restore console buffer contents
    COORD buffer_coord = { 0, 0 };
    SMALL_RECT write_region = {
        0, 0,
        (SHORT)(viewport.original_state.buffer_size.X - 1),
        (SHORT)(viewport.original_state.buffer_size.Y - 1)
    };

    WriteConsoleOutput(h_console, viewport.original_state.buffer,
        viewport.original_state.buffer_size, buffer_coord, &write_region);

    // Restore cursor position
    SetConsoleCursorPosition(h_console, viewport.original_state.cursor_pos);
}

void render_viewport(viewport_t& viewport, int mode, const std::string& command_buffer) {
    update_scroll(viewport);
    clear_screen();

    int content_height = viewport.height - 2;

    // Check if we are in binary view
    if (viewport.is_binary_view) {
        // Combine all lines into a single string
        std::string data;
        for (int i = 0; i < viewport.buffer.lines.size(); i++) {
            data += viewport.buffer.lines[i];
            if (i < viewport.buffer.lines.size() - 1) data += '\n';
        }

        // Determine how many bytes per line fit on the sceen
        int bytes_per_line = viewport.width / 3 - PADDING_BINARY_VIEW;
        int total_bytes = (int)data.size();
        int start_byte = viewport.scroll_offset * bytes_per_line;

        for (int row = 0; row < content_height; ++row) {
            int offset = start_byte + row * bytes_per_line;
            if (offset >= total_bytes) {
                printf(BLU "~" CRESET "\n");
                continue;
            }

            // Print the line number / byte offset
            printf(CYN "%06X: " CRESET, offset);

            // Print bytes in hex
            for (int b = 0; b < bytes_per_line && offset + b < total_bytes; ++b) {
                unsigned char byte = (unsigned char)(data[offset + b]);
                printf("%02X ", byte);
            }
            printf("\n");
        }
    }

    // Render contents in text view
    else {
        // Display file content with line numbers
        for (int i = 0; i < content_height; i++) {
            int line_idx = i + viewport.scroll_offset;

            if (line_idx < viewport.buffer.lines.size()) {
                // Line number
                printf(CYN "%d.   " CRESET, line_idx + 1);

                // Line content
                std::cout << highlight_line(viewport.buffer.lines[line_idx]);
            }
            else {
                // Empty
                printf(BLU "~" CRESET);
            }
            std::cout << '\n';
        }
    }

    // Status bar
    std::cout << std::string(viewport.width, '-') << '\n';

    // Create the status line components
    std::string left_status;
    switch (mode) {
    case EDITOR_NORMAL_MODE:
        if (viewport.buffer.name.empty()) {
            left_status = "[No Name]";
        }
        else {
            left_status = "\"" + viewport.buffer.name + "\"";
        }
        if (viewport.buffer.newfile) left_status += YEL " [New]" CRESET;
        break;

    case EDITOR_INSERT_MODE:
        left_status = "-- INSERT --";
        break;

    case EDITOR_COMMAND_MODE:
        left_status = command_buffer;
        break;
    }

    // Create right status
    char right_status[128];
    snprintf(right_status, sizeof(right_status), "%s    %d,%d    %zu lines",
        viewport.buffer.modified ? RED "Not saved" CRESET : GRN "Saved" CRESET,
        viewport.cursor_row + 1, viewport.cursor_col + 1,
        viewport.buffer.lines.size()
    );

    // Calculate spacing
    int left_len = (int)left_status.length();
    int right_len = (int)strlen(right_status);

    int spacing = viewport.width - left_len - right_len;
    spacing += PADDING_STATUS_BAR;

    // Print status line
    printf("%s%*s%s", left_status.c_str(), spacing, "", right_status);

    std::cout << std::flush;

    // Calculate cursor position
    HANDLE hConsole = GetStdHandle(STD_OUTPUT_HANDLE);
    COORD cursorPos;

    int line_number = viewport.cursor_row + 1;
    int digits = (int)std::to_string(line_number).length();
    int prefix_width = digits + 4;

    cursorPos.X = prefix_width + viewport.cursor_col;
    cursorPos.Y = viewport.cursor_row - viewport.scroll_offset;

    // Make sure cursor is visible
    CONSOLE_CURSOR_INFO cursorInfo;
    cursorInfo.dwSize = 100;
    cursorInfo.bVisible = TRUE;
    SetConsoleCursorInfo(hConsole, &cursorInfo);

    // Set cursor position
    SetConsoleCursorPosition(hConsole, cursorPos);

}

void cleanup_viewport(viewport_t& viewport) {
    restore_console_state(viewport);

    if (viewport.original_state.buffer != nullptr) {
        delete[] viewport.original_state.buffer;
        viewport.original_state.buffer = nullptr;
    }
}