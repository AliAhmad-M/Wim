#pragma once

#include "editor.hpp"
#include <string>

// Execute a single Ex command string (without leading ':').
// Returns false when the editor main loop should terminate.
bool execute_ex_command_line(editor_t& editor, const std::string& raw_cmd);

// Load startup configuration from %USERPROFILE%\.wimrc and local .wimrc if present
void load_wimrc(editor_t& editor);

