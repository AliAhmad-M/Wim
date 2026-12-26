#pragma once

#include <stdbool.h>
#include <string>

typedef enum {
    EVT_NONE = 0,
    EVT_KEY,
    EVT_MOUSE_CLICK,
    EVT_MOUSE_DRAG,
    EVT_MOUSE_RELEASE,
    EVT_MOUSE_WHEEL,
    EVT_RESIZE
} input_event_type_t;

typedef enum {
    SKEY_NONE = 0,
    SKEY_UP,
    SKEY_DOWN,
    SKEY_LEFT,
    SKEY_RIGHT,
    SKEY_HOME,
    SKEY_END,
    SKEY_PGUP,
    SKEY_PGDN,
    SKEY_DELETE,
    SKEY_BACKSPACE,
    SKEY_ENTER,
    SKEY_TAB,
    SKEY_ESCAPE
} special_key_t;

typedef struct {
    input_event_type_t type;
    int ch;                     // ASCII code (or lowercase 'a'..'z' / '/' for Ctrl combos; 0 for non-ASCII UTF-8)
    char utf8[8];               // Null-terminated UTF-8 sequence for any printable character (ASCII or multi-byte)
    special_key_t special;
    bool ctrl;
    bool shift;
    bool alt;
    bool is_paste_burst;
    int mouse_x;
    int mouse_y;
    int wheel_delta;
} input_event_t;

// Configure Win32 console input/output codepages (UTF-8) and raw modal keyboard/mouse mode
void init_console_input();

// Restore original Win32 console input mode and codepages
void cleanup_console_input();

// Block until next meaningful keyboard, mouse, or window-resize event arrives
input_event_t read_input_event();
