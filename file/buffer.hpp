#pragma once

#include <stdbool.h>
#include <stdint.h>
#include <string>
#include <vector>

typedef enum {
    NONE = 0,
    RLE = 1
} encoding_flag_t;

typedef enum {
    EOL_LF = 0,
    EOL_CRLF = 1
} eol_type_t;

typedef struct {
    std::string name;
    std::vector<std::string> lines;

    // Flags & metadata
    bool modified;
    bool newfile;
    bool has_trailing_newline;
    eol_type_t eol;
    encoding_flag_t encoding;
    uint64_t disk_mtime;
} file_buffer_t;

// Query file last-write timestamp on disk (0 if file does not exist)
uint64_t query_file_mtime(const std::string& filename);

// Check whether the file on disk has changed since buffer was last read/written
bool is_buffer_externally_modified(const file_buffer_t& buffer);

// Create an empty unnamed scratch buffer
file_buffer_t create_empty_buffer();

// Load an existing file or initialize a new named buffer
file_buffer_t load_file(const std::string& filename, encoding_flag_t eflag = NONE);

// Save a file buffer to disk
int save_file(file_buffer_t& file, encoding_flag_t eflag);
