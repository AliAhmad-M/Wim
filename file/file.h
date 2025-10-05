#pragma once

#define _CRT_SECURE_NO_WARNINGS

#include <stdio.h>
#include <stdlib.h>
#include <stdbool.h>
#include <vector>
#include <string>

typedef struct {
	std::string name;
	std::vector<std::string> lines;
	
	// Flags
	bool modified;
	bool newfile;
} file_buffer_t;

// Load or create new file
file_buffer_t load_file(const std::string& filename);

// Save a file buffer and exit
int save_file(const file_buffer_t& file);
