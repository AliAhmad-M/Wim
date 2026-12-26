#pragma once

#include <string>

typedef struct {
    std::string text;
    bool is_linewise;
} clipboard_data_t;

// Store text into internal register and optionally sync to Windows clipboard
bool clipboard_set(const std::string& text, bool is_linewise, bool sync_os);

// Retrieve text from Windows clipboard (if sync_os) or internal register
clipboard_data_t clipboard_get(bool sync_os);

