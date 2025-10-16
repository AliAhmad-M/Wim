#define _CRT_SECURE_NO_WARNINGS

#include "buffer.hpp"
#include "rle.hpp"
#include "huffman.hpp"

#include <fstream>
#include <iostream>

#define ENCODING_TYPE_RLE 1
#define ENCODING_TYPE_HFM 2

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

int save_file(file_buffer_t& buffer, int eflag) {
    // If existing file and not modified
    if (!buffer.modified && !buffer.newfile && eflag == 0) return 0;

    // Open file for writing
    FILE* fp = fopen(buffer.name.c_str(), "w");
    if (fp == NULL) return -1;
    
    // Write lines from buffer
    for (size_t i = 0; i < buffer.lines.size(); i++) {
        switch (eflag) {
        case ENCODING_TYPE_RLE: {
            std::string encoded;
            rle_encode(buffer.lines[i], encoded);
            fputs(encoded.c_str(), fp);

            break;
        }

        case ENCODING_TYPE_HFM: {
            break;
        }

        default: {
            fputs(buffer.lines[i].c_str(), fp);
            break;
        }
        }
        
        // Add newline
        if (i < buffer.lines.size() - 1) fputc('\n', fp);
    }

    fclose(fp);
    return 0;
}