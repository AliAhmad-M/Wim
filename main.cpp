#include "edit/editor.hpp"
#include <stdio.h>
#include <string.h>
#include <stdbool.h>
#include <string>
#include <vector>

static void print_usage() {
    printf("Wim - Windows Terminal Code Editor\n\n");
    printf("Usage: wim [file1 file2 ...] [options]\n");
    printf("Options:\n");
    printf("  -rle        Decode/open RLE encoded file(s)\n");
    printf("  -b          Open file(s) in binary hex view mode\n");
    printf("  -h, --help  Show this help message\n");
}

int main(int argc, char* argv[]) {
    encoding_flag_t eflag = NONE;
    bool is_binary_view = false;
    std::vector<std::string> filenames;

    for (int i = 1; i < argc; i++) {
        if (strcmp(argv[i], "-h") == 0 || strcmp(argv[i], "--help") == 0) {
            print_usage();
            return 0;
        } else if (strcmp(argv[i], "-rle") == 0) {
            eflag = RLE;
        } else if (strcmp(argv[i], "-b") == 0) {
            is_binary_view = true;
        } else if (argv[i][0] == '-' && strlen(argv[i]) > 1) {
            printf("Warning: Unknown option '%s' ignored.\n", argv[i]);
        } else {
            filenames.push_back(argv[i]);
        }
    }

    // Initialize editor (opens scratch [No Name] buffer if no filenames passed)
    editor_t editor = init_editor_files(filenames, eflag, is_binary_view);

    // Run main modal loop
    editor_update(editor);

    // Restore console and cleanup
    cleanup_editor(editor);

    return 0;
}
