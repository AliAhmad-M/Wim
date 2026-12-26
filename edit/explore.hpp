#pragma once

#include <string>
#include <vector>

struct editor_s;

// Check if `path` is an existing directory on disk
bool path_is_directory(const std::string& path);

// Build `[Explorer]` buffer contents for a directory path
bool build_explorer_listing(const std::string& dir_path, std::string& out_resolved_dir, std::vector<std::string>& out_lines);

// Extract target path for a given row in an `[Explorer]` buffer; returns false on banner rows
bool resolve_explorer_entry(const std::string& explorer_dir, const std::string& line, std::string& out_path, bool& out_is_dir);

// Perform `<Tab>` / `<Shift+Tab>` completion on a `:` command buffer (verbs, `:set` options, and disk paths)
void complete_ex_prompt(std::string& cmd_buf, bool reverse, std::string& out_hint);

// Reset `<Tab>` completion cycle state whenever the user types or edits the prompt manually
void reset_ex_completion();

// Scan workspace recursively for project source/config files (for `Ctrl+P` / `:find`)
void scan_workspace_files(const std::string& root_dir, std::vector<std::string>& out_files, size_t max_files = 4000);

// Filter and rank project files against a fuzzy/substring query
void filter_fuzzy_files(const std::vector<std::string>& all_files, const std::string& query, std::vector<std::string>& out_matches, size_t limit = 10);

