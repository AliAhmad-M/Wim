#pragma once

#include <Windows.h>
#include <vector>

#include "../file/buffer.hpp"

typedef struct {
    CHAR_INFO* buffer;
    COORD buffer_size;
    SMALL_RECT window;
    COORD cursor_pos;

} console_state_t;

typedef struct {

    // Console properties
    int width;
    int height;
    
    // Cursor properties
    int cursor_row;
    int cursor_col;
    int scroll_offset;

    // File buffer
    file_buffer_t buffer;

    // File view
    bool is_binary_view;
    
    // Console state
    console_state_t original_state;
} viewport_t;

viewport_t init_viewport(const file_buffer_t& buffer);

void save_console_state(viewport_t& viewport);
void restore_console_state(const viewport_t& viewport);

void clear_screen();
void render_viewport(const viewport_t& viewport, int mode, const std::string& command_buffer);

void cleanup_viewport(viewport_t& viewport);