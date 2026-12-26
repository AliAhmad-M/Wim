#pragma once

// Standard ANSI foreground colors
#define BLK "\x1b[0;30m"
#define RED "\x1b[0;31m"
#define GRN "\x1b[0;32m"
#define YEL "\x1b[0;33m"
#define BLU "\x1b[0;34m"
#define MAG "\x1b[0;35m"
#define CYN "\x1b[0;36m"
#define WHT "\x1b[0;37m"

// Bright / bold foreground colors
#define BBLK "\x1b[90m"
#define BRED "\x1b[91m"
#define BGRN "\x1b[92m"
#define BYEL "\x1b[93m"
#define BBLU "\x1b[94m"
#define BMAG "\x1b[95m"
#define BCYN "\x1b[96m"
#define BWHT "\x1b[97m"

// Text attributes & backgrounds
#define CBOLD       "\x1b[1m"
#define CDIM        "\x1b[2m"
#define CREVERSE    "\x1b[7m"
#define BG_VISUAL   "\x1b[48;5;238m"
#define BG_SEARCH   "\x1b[48;5;136m\x1b[38;5;16m"
#define BG_SEARCH_CUR "\x1b[48;5;214m\x1b[38;5;16m"
#define BG_BRACKET  "\x1b[48;5;240m\x1b[97m"
#define BG_STATUS   "\x1b[48;5;236m"
#define BG_TAB_ACT  "\x1b[48;5;238m\x1b[97m"
#define BG_TAB_IDLE "\x1b[48;5;234m\x1b[37m"
#define BG_CURLINE  "\x1b[48;5;234m"

#define CRESET "\x1b[0m"

// Virtual Terminal screen & cursor control sequences
#define VT_ALT_SCREEN_ON  "\x1b[?1049h"
#define VT_ALT_SCREEN_OFF "\x1b[?1049l"
#define VT_HOME           "\x1b[H"
#define VT_CLEAR_EOL      "\x1b[K"
#define VT_CLEAR_SCREEN   "\x1b[2J"
#define VT_HIDE_CURSOR    "\x1b[?25l"
#define VT_SHOW_CURSOR    "\x1b[?25h"
#define VT_CURSOR_DEFAULT "\x1b[0 q"
#define VT_CURSOR_BLOCK   "\x1b[2 q"
#define VT_CURSOR_BAR     "\x1b[6 q"
