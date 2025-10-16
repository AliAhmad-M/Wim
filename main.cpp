#include "edit/editor.hpp"
#include <stdio.h>
#include <string.h>

int main(int argc, char* argv[]) {
    // Check if filename was provided
    if (argc < 2) {
        printf("Usage: wim <filename> [-rle | -hfm] [-b]\n");
        return 1;
    }

    // Default encoding flag
    encoding_flag_t eflag = NONE;

    // Parse optional encoding flag
    if (argc >= 3) {
        if (strcmp(argv[2], "-rle") == 0) eflag = RLE;
        if (strcmp(argv[2], "-hfm") == 0) eflag = HFM;
    }

    // Initialize editor with the filename
    editor_t editor = init_editor(argv[1], eflag);

    // Run the main editor loop
    editor_update(editor);

    // Cleanup and restore console state
    cleanup_editor(editor);

    return 0;
}
