#include "file.h"
#include <fstream>
#include <iostream>

file_buffer_t load_file(const std::string& filename) {
    file_buffer_t buffer;

    buffer.name = filename;
    buffer.modified = false;
    buffer.newfile = false;

    // Open file for reading
    FILE* file = fopen(filename.c_str(), "r");

    // If file doesn't exist, create empty buffer
    if (file == NULL) {
        buffer.lines.push_back("");
        buffer.newfile = true;

        return buffer;
    }

    // Read file line by line
    char line[4096];
    while (fgets(line, sizeof(line), file) != NULL) {
        // Remove '\n' and '\r' characters
        size_t line_length = strlen(line);
        
        if (line_length > 0 && line[line_length - 1] == '\n') {
            line[line_length - 1] = '\0';
        }

        if (line_length > 0 && line[line_length - 1] == '\r') {
            line[line_length - 1] = '\0';
        }

        buffer.lines.push_back(std::string(line));
    }

    fclose(file);

    // Ensure at least one line exists
    if (buffer.lines.empty()) {
        buffer.lines.push_back("");
    }

    return buffer;
}

int save_file(const file_buffer_t& buffer) {
    // If existing file and not modified
    if (!buffer.modified && !buffer.newfile) return 0;

    // Open file for writing
    FILE* fp = fopen(buffer.name.c_str(), "w");
    if (fp == NULL) return -1;
    
    // Write lines from buffer
    for (size_t i = 0; i < buffer.lines.size(); i++) {
        fputs(buffer.lines[i].c_str(), fp);
        fputc('\n', fp);
    }

    fclose(fp);
    return 0;
}