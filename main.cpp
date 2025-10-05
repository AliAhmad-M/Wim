#include "edit/editor.h"
#include <iostream>

int main(int argc, char* argv[]) {
    // Check if filename was provided
    if (argc < 2) {
        printf("Usage: wim <filename>\n");
        return 1;
    }

    // Initialize editor with the filename
    editor_t editor = init_editor(argv[1]);

    // Run the main editor loop
    editor_update(editor);

    // Cleanup and restore console state
    cleanup_editor(editor);

    return 0;
}