#include "edit/editor.hpp"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>

int main(int argc, char* argv[]) {
    if (argc < 2) {
        printf("Usage: wim <filename> [options]\n");
        printf("Options:\n");
        printf("-rle\tDecode RLE encoded file\n");
        printf("-hfm\tDecode Huffman encoded file\n");
        printf("-b  \tOpen file in binary view mode\n");
        
        return 1;
    }

    // Default flags
    encoding_flag_t eflag = NONE;
    bool is_binary_view = false;

    // Parse flags
    for (int i = 2; i < argc; i++) {
        if (strcmp(argv[i], "-rle") == 0) {
            eflag = RLE;
        }
        else if (strcmp(argv[i], "-hfm") == 0) {
            eflag = HFM;
        }
        else if (strcmp(argv[i], "-b") == 0) {
            is_binary_view = true;
        }
        else {
            printf("Warning: Unknown option '%s' ignored.\n", argv[i]);
        }
    }

    // Initialize editor
    editor_t editor = init_editor(argv[1], eflag, is_binary_view);

    // Run main loop
    editor_update(editor);

    // Cleanup
    cleanup_editor(editor);

    return 0;
}
