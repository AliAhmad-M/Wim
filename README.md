# Wim

**Wim** is a fast, zero-dependency modal code editor for Windows terminals (`Windows Terminal`, `PowerShell`, `cmd.exe`), written in clean C-style C++ on top of the Win32 Console API and Virtual Terminal sequences.

---

## Features

- **Flicker-Free Rendering**: Single-write Virtual Terminal frame buffer (`\x1b[?1049h` alternate screen) with dynamic window resize, horizontal scrolling, tab-stop expansion, block/bar cursor shapes, and UTF-8 wide-glyph support.
- **Code-Focused Syntax & Smart Editing**: Multi-line syntax highlighting (`C/C++`, `Python`, `JSON`, `Markdown`, `Shell/PowerShell`), live matching-bracket highlighting, `{|}` brace expansion on `Enter`, electric `}` auto-dedent, auto-pairs, `gcc` comment toggling, text objects (`ciw`, `ci"`, `di{`), and `.` dot-repeat.
- **Native Windows Clipboard Sync**: Yank (`y`, `yy`) and paste (`p`, `P`, or `Ctrl+V` in Insert mode) sync bidirectionally with the Windows system clipboard by default.
- **Project Workflow Built In**:
  - Multi-buffer tab bar (`:e`, `:bn`, `:bp`, `gt`, `gT`, `:ls`)
  - Vertical & horizontal split panes (`:vs`, `:sp`, `Ctrl+W`, mouse click-to-focus)
  - Built-in directory explorer (`:Ex` / `wim .`) and interactive fuzzy file finder (`Ctrl+P`)
  - Build & shell runner (`:make` with auto-detected MSBuild/CMake/Make + `:cn`/`:cp` error jumping, and `:!<cmd>`)
- **Extras**: 128-step Undo/Redo (`u` / `Ctrl+R`) with saved-state tracking, external file-change protection (`E505`), binary Hex + ASCII inspector (`-b` / `:b` / `:t`), optional Run-Length Encoding (`-rle`), and `~/.wimrc` startup configuration.

---

## Building & Setup

### Build with Visual Studio or MSBuild

Open `Wim.sln` in Visual Studio and build **Release | x64**, or build from PowerShell using `MSBuild`:

```powershell
msbuild Wim.sln /m /p:Configuration=Release /p:Platform=x64
```

The compiled executable is written to:

```text
build\output\x64\Release\wim.exe
```

### Add `wim` to Your Windows `PATH` (Optional)

Run once in PowerShell so `wim` is available from any folder:

```powershell
$wimDir = "D:\Programs\Programming\Projects\C++\Wim\build\output\x64\Release"
[Environment]::SetEnvironmentVariable("Path", [Environment]::GetEnvironmentVariable("Path", "User") + ";$wimDir", "User")
```

*(Restart your terminal afterward.)*

---

## Command-Line Usage

```powershell
wim                             # Open an empty [No Name] scratch buffer
wim main.cpp                    # Open a single file
wim main.cpp edit\editor.cpp    # Open multiple files in buffer tabs
wim .                           # Open the current folder in the built-in Explorer
wim data.bin -b                 # Open directly in binary Hex + ASCII view
wim secret.rle -rle             # Decode and open an RLE-encoded file
wim --help                      # Print CLI usage
```

---

## Keybindings Reference

### 1. Modes

| Key | Action |
| :--- | :--- |
| `i` / `a` | Enter **Insert** mode before / after cursor |
| `I` / `A` | Enter **Insert** mode at first non-blank / end of line |
| `o` / `O` | Open new auto-indented line below / above cursor and enter **Insert** mode |
| `v` / `V` | Enter character-wise **Visual** / line-wise **Visual Line** mode |
| `:` | Enter **Command** prompt |
| `/` / `?` | Enter forward / backward **Search** prompt |
| `Ctrl+P` | Open interactive **Fuzzy File Finder** |
| `Esc` / `Ctrl+C` | Return to **Normal** mode |

---

### 2. Navigation & Motions

*(Most motions accept a numeric count prefix, e.g. `5j`, `3w`, `42G`.)*

| Key | Motion |
| :--- | :--- |
| `h` `j` `k` `l` / Arrows | Move left, down, up, right (UTF-8 codepoint aware) |
| `w` / `b` / `e` | Next word start / previous word start / word end |
| `0` / `^` / `$` | Column 0 / first non-blank character / end of line |
| `Home` / `End` | Start / end of line (works in Normal and Insert modes) |
| `gg` / `G` / `<N>G` | First line / last line / line `<N>` |
| `:<N>` | Jump to line `<N>` |
| `{` / `}` | Jump to previous / next paragraph or code block |
| `%` | Jump to matching bracket `()`, `[]`, `{}` |
| `Ctrl+D` / `Ctrl+U` | Scroll half-page down / up |
| `PgDn` / `PgUp` (`Ctrl+F` / `Ctrl+B`) | Scroll full-page down / up |
| Mouse Wheel / Click / Drag | Scroll viewport / place cursor (or switch tabs & splits) / select text |

---

### 3. Editing, Operators & Text Objects

| Key | Action |
| :--- | :--- |
| `x` / `X` | Delete character under / before cursor |
| `r<char>` | Replace character(s) under cursor with `<char>` |
| `s` / `S` | Delete character / line and enter Insert mode |
| `D` / `C` | Delete / change from cursor to end of line |
| `J` | Join current line with next line |
| `~` | Toggle character case (works with counts and Visual selection) |
| `dd` / `cc` / `yy` | Delete / change / yank whole line(s) |
| `d<motion>` / `c<motion>` / `y<motion>` | Delete / change / yank across motion (e.g. `dw`, `d$`, `c^`, `yG`, `d%`) |
| `>>` / `<<` (or `><motion>`) | Indent / unindent line(s) (in Visual mode: `>` and `<`) |
| `gcc` / `gc<motion>` / `Ctrl+/` | Toggle line comments (`//` or `#` by filetype; `gc` in Visual mode) |
| `p` / `P` | Paste from clipboard after / before cursor (synced with Windows clipboard) |
| `u` / `Ctrl+R` | Undo / Redo (up to 128 states; clears `[+]` when back at saved state) |
| `.` | Repeat last Normal or Insert edit (supports `<count>.`) |
| `Ctrl+S` | Quick-save active file (works in Normal and Insert modes) |

#### Supported Text Objects (use after `d`, `c`, `y`, or `v`)
- **Words**: `iw`, `aw` (word), `iW`, `aW` (whitespace-delimited WORD)
- **Quotes**: `i"`, `a"`, `i'`, `a'`, `` i` ``, `` a` ``
- **Brackets & Blocks**: `i(`, `a(` (or `ib`, `ab`), `i[`, `a[`, `i{`, `a{` (or `iB`, `aB`), `i<`, `a<`
- *Examples*: `ciw` (change inner word), `ci"` (change string contents), `da(` (delete parentheses and contents), `di{` (delete inner lines of `{ ... }` block), `vi{` (visually select block body).

#### Insert-Mode Smart Coding Keys
- `Enter`: Preserves indentation, indents deeper after `{` / `:` (Python), and expands `{|}` into a 3-line indented block.
- `}`: Auto-dedents on leading-whitespace lines to align with the opening block.
- `Tab` / `Shift+Tab`: Insert soft/hard tab / unindent current line in place.
- `Backspace`: Deletes empty delimiter pairs (`()` / `""` / `{}`) together and unindents soft-tab spaces cleanly.
- `Ctrl+V`: Pastes directly from the Windows clipboard without staircase auto-indent issues.

---

### 4. Search & Substitute

| Command / Key | Action |
| :--- | :--- |
| `/pattern` / `?pattern` | Search forward / backward |
| `n` / `N` | Jump to next / previous match |
| `*` | Search forward for the identifier under the cursor |
| `:noh` | Clear search highlighting |
| `:s/old/new/[gi]` | Substitute on current line (`g` = all on line, `i` = ignore case, `I` = match case) |
| `:%s/old/new/[gi]` | Substitute across entire buffer |
| `:<r1>,<r2>s/old/new/g` | Substitute across line range (tip: press `:` from Visual mode to prefill `:'<,'>` range!) |

---

### 5. Buffers, Window Splits, Explorer & Fuzzy Finder

#### Multi-Buffer Management
| Command / Key | Action |
| :--- | :--- |
| `:e <path>` | Open file (or directory) in a buffer (`<Tab>` autocompletes paths) |
| `:e!` | Discard unsaved changes and reload file from disk |
| `:enew` | Open a new empty `[No Name]` buffer |
| `:bn` / `:bp` (or `gt` / `gT`) | Switch to next / previous buffer tab |
| `:b <N\|name>` | Switch to buffer number `<N>` or matching name (`:b` with no args enters Hex view) |
| `:ls` | List all open buffers in the status bar |
| `:bd` / `:bd!` | Close active buffer (use `!` to discard unsaved edits) |

#### Window Splits
| Command / Key | Action |
| :--- | :--- |
| `:vs [path]` / `:sp [path]` | Open vertical (side-by-side) or horizontal (top/bottom) split |
| `:only` (or `Ctrl+W o`) | Close inactive split and make active pane full-screen |
| `Ctrl+W w` | Toggle focus between split panes |
| `Ctrl+W h` / `j` / `k` / `l` | Focus left / bottom / top / right split pane |
| `Ctrl+W v` / `Ctrl+W s` | Split active buffer vertically / horizontally |
| `Ctrl+W c` (or `:q`) | Close active split pane |
| `Ctrl+W x` | Swap split pane positions |
| `Ctrl+W >` / `<` / `=` | Widen, narrow, or equalize split ratio (50/50) |

#### Directory Explorer (`:Ex [dir]`)
- `j` / `k` / `/` / Mouse: Move through directories and files
- `Enter` / `l`: Enter directory or open file in current pane
- `v`: Open file in vertical split (or in the adjacent code pane when using `:vs .` as a sidebar!)
- `s`: Open file in horizontal split
- `-` / `h` / `Backspace`: Go up to parent directory (`..`)
- `r`: Refresh directory listing

#### Fuzzy File Finder (`Ctrl+P` or `:find`)
- Type any characters to fuzzy-filter workspace files
- `Up` / `Down` / `Tab` / `Shift+Tab` / `Ctrl+J` / `Ctrl+K`: Select candidate
- `Enter`: Open file in active pane
- `Ctrl+V`: Open file in a vertical split
- `Esc`: Cancel

---

### 6. Build, Shell, Saving & Special Modes

| Command | Action |
| :--- | :--- |
| `:w [path]` / `:w!` | Save buffer (`:w` blocks with `E505` if modified externally on disk; `:w!` forces overwrite) |
| `:w -rle [path]` | Save buffer compressed with Wim's Run-Length Encoding |
| `:wa` | Save all modified named buffers |
| `:q` / `:q!` | Close active split or quit (`:q!` discards unsaved changes) |
| `:qa` / `:qa!` / `:wqa` | Quit all / force quit all / save all and quit |
| `:checktime` | Check if the current file changed on disk outside Wim |
| `:!<cmd>` | Run shell command (e.g. `:!git status`, `:!git diff`) and show output in `[Shell Output]` |
| `:make [args]` | Build project (auto-detects MSBuild via `vswhere`, CMake, or Make) and parse diagnostics |
| `:cn` / `:cp` | Jump to next / previous compiler error or warning (or press `Enter` on an error line in `[Build Output]`) |
| `:b` (or `:hex`) / `:t` (or `:text`) | Switch between Binary Hex+ASCII view and Text view |

*(Note: At the `:` and `/` prompts, press `Up`/`Down` to browse command/search history and `Tab`/`Shift+Tab` to autocomplete commands, `:set` options, and file paths.)*

---

## Configuration (`.wimrc` & `:set`)

On startup, Wim automatically loads `%USERPROFILE%\.wimrc` and `./.wimrc` (if present). Each line is a standard `:` command (`#` or `"` starts a comment):

```vim
# Example %USERPROFILE%\.wimrc
set tabstop=4
set expandtab
set autoindent
set autopairs
set number
set relativenumber
set cursorline
set hlsearch
set noignorecase
set clipboard
```

### Available `:set` Options

| Option | Short | Default | Description |
| :--- | :--- | :--- | :--- |
| `tabstop=<1..16>` | `ts` | `4` | Visual width of tab stops and soft-tab indentation |
| `expandtab` / `noexpandtab` | `et` / `noet` | `expandtab` | Insert spaces instead of `\t` on `Tab` and auto-indent |
| `autoindent` / `noautoindent` | `ai` / `noai` | `autoindent` | Copy indentation and expand `{}` blocks on `Enter` |
| `autopairs` / `noautopairs` | `ap` / `noap` | `autopairs` | Auto-close and skip over `()`, `[]`, `{}`, `""`, `''` |
| `number` / `nonumber` | `nu` / `nonu` | `number` | Show line-number gutter |
| `relativenumber` / `norelativenumber` | `rnu` / `nornu` | `nornu` | Show relative line distances for count motions (`5j`, `3dd`) |
| `syntax` / `nosyntax` | `syn` / `nosyn` | `syntax` | Enable filetype syntax highlighting |
| `cursorline` / `nocursorline` | `cul` / `nocul` | `cursorline` | Subtle background highlight on current cursor line |
| `hlsearch` / `nohlsearch` | `hls` / `nohls` | `hlsearch` | Highlight active search matches |
| `ignorecase` / `noignorecase` | `ic` / `noic` | `noic` | Case-insensitive `/` search and `:s` substitution |
| `clipboard` / `noclipboard` | `cb` / `nocb` | `clipboard` | Sync yank/paste directly with the Windows clipboard |
| `fileformat=dos\|unix` | `ff` | *(detected)* | Convert buffer line endings between `CRLF` (`dos`) and `LF` (`unix`) |
| `filetype=<ext>` | `ft` | *(detected)* | Override syntax highlighting (`cpp`, `py`, `json`, `md`, `sh`, `txt`) |
| `makeprg=<cmd>` | — | *(auto)* | Custom build command executed by `:make` |

---

## Codebase Layout

```text
Wim/
├── main.cpp              # CLI argument parser & entrypoint
├── common/
│   ├── clipboard.*       # Bidirectional Win32 clipboard (CF_UNICODETEXT <-> UTF-8)
│   ├── color.hpp         # ANSI palette & Virtual Terminal escape definitions
│   ├── config.hpp        # Runtime configuration struct (editor_config_t)
│   ├── input.*           # Raw Win32 keyboard, UTF-16->UTF-8, mouse & resize events
│   └── utf8.*            # UTF-8 codepoint decoder, encoder & cell-width metrics
├── file/
│   ├── buffer.*          # Arbitrary-length file loader/saver, EOL & disk mtime checks
│   └── rle.*             # Run-Length Encoding encoder & decoder
├── undo/
│   └── stack.*           # 128-state Undo/Redo stack with saved-state tracking
├── view/
│   ├── syntax.*          # Multi-line lexer & matching-bracket scanner
│   └── viewport.*        # Flicker-free single/split-pane renderer & fuzzy popup
└── edit/
    ├── command.*         # Ex command interpreter (:w, :q, :vs, :Ex, :set, .wimrc)
    ├── editor.*          # Modal state machine, multi-buffer & split-pane manager, '.' repeat
    ├── explore.*         # :Ex directory tree, <Tab> completion & Ctrl+P fuzzy matcher
    ├── motion.*          # Vim motions, range delete/indent & smart auto-indent/pairs
    ├── search.*          # Visual mode operators, yank/paste, search & :s substitution
    ├── shell.*           # Win32 pipe command runner (:!cmd, :make) & quickfix parser
    └── textobj.*         # Word/quote/bracket text objects & filetype comment toggler
```

