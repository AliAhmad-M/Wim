#include "explore.hpp"

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <algorithm>
#include <ctype.h>

static std::string to_lower_str(const std::string& s) {
    std::string out = s;
    for (size_t i = 0; i < out.size(); i++) {
        out[i] = (char)tolower((unsigned char)out[i]);
    }
    return out;
}

static bool starts_with_icase(const std::string& s, const std::string& prefix) {
    if (prefix.size() > s.size()) return false;
    for (size_t i = 0; i < prefix.size(); i++) {
        if (tolower((unsigned char)s[i]) != tolower((unsigned char)prefix[i])) {
            return false;
        }
    }
    return true;
}

bool path_is_directory(const std::string& path) {
    if (path.empty()) return false;
    DWORD attr = GetFileAttributesA(path.c_str());
    return (attr != INVALID_FILE_ATTRIBUTES) && ((attr & FILE_ATTRIBUTE_DIRECTORY) != 0);
}

static std::string resolve_full_dir(const std::string& dir_path) {
    std::string target = dir_path.empty() ? "." : dir_path;
    char full_buf[MAX_PATH * 2];
    DWORD len = GetFullPathNameA(target.c_str(), sizeof(full_buf), full_buf, NULL);
    std::string res = (len > 0 && len < sizeof(full_buf)) ? std::string(full_buf) : target;
    while (res.size() > 3 && (res.back() == '\\' || res.back() == '/')) {
        res.pop_back();
    }
    return res;
}

bool build_explorer_listing(const std::string& dir_path, std::string& out_resolved_dir, std::vector<std::string>& out_lines) {
    std::string full = resolve_full_dir(dir_path);
    if (!path_is_directory(full)) {
        return false;
    }

    out_resolved_dir = full;
    out_lines.clear();
    out_lines.push_back("\" ============================================================================");
    out_lines.push_back("\" Wim Explorer: " + full);
    out_lines.push_back("\" [Enter/l] Open   [v] V-Split   [s] H-Split   [-/h] Up Dir   [r] Refresh");
    out_lines.push_back("\" ============================================================================");
    out_lines.push_back("../");

    std::string pattern = full;
    if (pattern.back() != '\\' && pattern.back() != '/') pattern += '\\';
    pattern += "*";

    WIN32_FIND_DATAA ffd;
    HANDLE h_find = FindFirstFileA(pattern.c_str(), &ffd);
    if (h_find == INVALID_HANDLE_VALUE) {
        return true;
    }

    std::vector<std::string> dirs;
    std::vector<std::string> files;

    do {
        std::string name = ffd.cFileName;
        if (name == "." || name == "..") continue;
        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            dirs.push_back(name + "/");
        } else {
            files.push_back(name);
        }
    } while (FindNextFileA(h_find, &ffd));

    FindClose(h_find);

    auto icase_cmp = [](const std::string& a, const std::string& b) {
        return to_lower_str(a) < to_lower_str(b);
    };
    std::sort(dirs.begin(), dirs.end(), icase_cmp);
    std::sort(files.begin(), files.end(), icase_cmp);

    for (size_t i = 0; i < dirs.size(); i++) out_lines.push_back(dirs[i]);
    for (size_t i = 0; i < files.size(); i++) out_lines.push_back(files[i]);
    return true;
}

bool resolve_explorer_entry(const std::string& explorer_dir, const std::string& line, std::string& out_path, bool& out_is_dir) {
    if (line.empty() || line[0] == '"') {
        return false;
    }

    std::string entry = line;
    out_is_dir = false;
    if (entry.back() == '/' || entry.back() == '\\') {
        out_is_dir = true;
        entry.pop_back();
    }

    std::string base = explorer_dir.empty() ? "." : explorer_dir;
    if (entry == "..") {
        std::string combined = base + "\\..";
        out_path = resolve_full_dir(combined);
        out_is_dir = true;
        return true;
    }

    std::string sep = (!base.empty() && (base.back() == '\\' || base.back() == '/')) ? "" : "\\";
    out_path = base + sep + entry;
    return true;
}

// Persistent Tab-completion cycle state
static std::string g_comp_prefix = "";
static std::string g_comp_last_result = "";
static std::vector<std::string> g_comp_items;
static int g_comp_idx = -1;

void reset_ex_completion() {
    g_comp_items.clear();
    g_comp_last_result.clear();
    g_comp_idx = -1;
}

static void collect_path_candidates(const std::string& typed_arg, std::string& out_dir_prefix, std::vector<std::string>& out_candidates) {
    out_candidates.clear();
    size_t slash = typed_arg.find_last_of("/\\");
    std::string search_dir;
    std::string name_prefix;

    if (slash == std::string::npos) {
        out_dir_prefix = "";
        search_dir = ".";
        name_prefix = typed_arg;
    } else {
        out_dir_prefix = typed_arg.substr(0, slash + 1);
        search_dir = typed_arg.substr(0, slash);
        if (search_dir.empty()) search_dir = "\\";
        name_prefix = typed_arg.substr(slash + 1);
    }

    std::string pattern = search_dir + "\\*";
    WIN32_FIND_DATAA ffd;
    HANDLE h_find = FindFirstFileA(pattern.c_str(), &ffd);
    if (h_find == INVALID_HANDLE_VALUE) return;

    std::vector<std::string> dirs;
    std::vector<std::string> files;
    do {
        std::string name = ffd.cFileName;
        if (name == "." || name == "..") continue;
        if (!starts_with_icase(name, name_prefix)) continue;

        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            char sep = (!out_dir_prefix.empty() && out_dir_prefix.back() == '/') ? '/' : '\\';
            dirs.push_back(name + sep);
        } else {
            files.push_back(name);
        }
    } while (FindNextFileA(h_find, &ffd));
    FindClose(h_find);

    auto icase_cmp = [](const std::string& a, const std::string& b) {
        return to_lower_str(a) < to_lower_str(b);
    };
    std::sort(dirs.begin(), dirs.end(), icase_cmp);
    std::sort(files.begin(), files.end(), icase_cmp);

    out_candidates.insert(out_candidates.end(), dirs.begin(), dirs.end());
    out_candidates.insert(out_candidates.end(), files.begin(), files.end());
}

void complete_ex_prompt(std::string& cmd_buf, bool reverse, std::string& out_hint) {
    out_hint.clear();
    if (cmd_buf.empty() || cmd_buf[0] != ':') return;

    // Continue active completion cycle
    if (!g_comp_items.empty() && cmd_buf == g_comp_last_result) {
        int n = (int)g_comp_items.size();
        g_comp_idx = reverse ? ((g_comp_idx - 1 + n) % n) : ((g_comp_idx + 1) % n);
        cmd_buf = g_comp_prefix + g_comp_items[g_comp_idx];
        g_comp_last_result = cmd_buf;

        for (int i = 0; i < std::min(n, 6); i++) {
            int idx = (g_comp_idx + i) % n;
            if (i > 0) out_hint += "  ";
            if (idx == g_comp_idx) out_hint += "[" + g_comp_items[idx] + "]";
            else out_hint += g_comp_items[idx];
        }
        return;
    }

    reset_ex_completion();
    std::string body = cmd_buf.substr(1);
    size_t sp = body.find(' ');

    if (sp == std::string::npos) {
        // Command verb completion
        static const char* const cmds[] = {
            "b", "bd", "bn", "bp", "checktime", "cn", "cp", "e", "edit", "enew",
            "Ex", "explore", "find", "help", "hex", "ls", "make", "noh", "only",
            "q", "qa", "set", "sp", "split", "text", "vs", "vsplit", "w", "wa", "wq", "wqa"
        };
        g_comp_prefix = ":";
        for (size_t i = 0; i < sizeof(cmds) / sizeof(cmds[0]); i++) {
            if (starts_with_icase(cmds[i], body)) {
                g_comp_items.push_back(cmds[i]);
            }
        }
    } else {
        std::string verb = body.substr(0, sp);
        size_t arg_start = sp + 1;
        while (arg_start < body.size() && body[arg_start] == ' ') arg_start++;
        std::string arg = body.substr(arg_start);

        if (verb == "set") {
            static const char* const opts[] = {
                "autoindent", "noautoindent", "autopairs", "noautopairs",
                "clipboard", "noclipboard", "cursorline", "nocursorline",
                "expandtab", "noexpandtab", "fileformat=dos", "fileformat=unix",
                "hlsearch", "nohlsearch", "ignorecase", "noignorecase",
                "makeprg=", "number", "nonumber", "relativenumber", "norelativenumber",
                "syntax", "nosyntax", "tabstop=4", "tabstop=2", "tabstop=8"
            };
            size_t last_sp = body.find_last_of(' ');
            std::string cur_tok = body.substr(last_sp + 1);
            g_comp_prefix = ":" + body.substr(0, last_sp + 1);
            for (size_t i = 0; i < sizeof(opts) / sizeof(opts[0]); i++) {
                if (starts_with_icase(opts[i], cur_tok)) {
                    g_comp_items.push_back(opts[i]);
                }
            }
        } else if (verb == "e" || verb == "edit" || verb == "w" || verb == "write" ||
                   verb == "vs" || verb == "vsplit" || verb == "sp" || verb == "split" ||
                   verb == "Ex" || verb == "explore") {
            std::string dir_prefix;
            collect_path_candidates(arg, dir_prefix, g_comp_items);
            g_comp_prefix = ":" + body.substr(0, arg_start) + dir_prefix;
        } else if (verb == "find" || verb == "f") {
            std::vector<std::string> all_files;
            scan_workspace_files(".", all_files, 2000);
            filter_fuzzy_files(all_files, arg, g_comp_items, 12);
            g_comp_prefix = ":" + body.substr(0, arg_start);
        }
    }

    if (g_comp_items.empty()) return;

    g_comp_idx = reverse ? ((int)g_comp_items.size() - 1) : 0;
    cmd_buf = g_comp_prefix + g_comp_items[g_comp_idx];
    g_comp_last_result = cmd_buf;

    int n = (int)g_comp_items.size();
    for (int i = 0; i < std::min(n, 6); i++) {
        int idx = (g_comp_idx + i) % n;
        if (i > 0) out_hint += "  ";
        if (idx == g_comp_idx) out_hint += "[" + g_comp_items[idx] + "]";
        else out_hint += g_comp_items[idx];
    }
}

static bool should_skip_dir(const std::string& name) {
    std::string low = to_lower_str(name);
    return low == ".git" || low == ".vs" || low == "build" || low == "out" ||
           low == "node_modules" || low == "target" || low == "__pycache__" ||
           low == ".cache" || low == "cmake-build-debug" || low == "cmake-build-release";
}

static bool should_skip_ext(const std::string& name) {
    size_t dot = name.find_last_of('.');
    if (dot == std::string::npos) return false;
    std::string ext = to_lower_str(name.substr(dot));
    return ext == ".obj" || ext == ".pdb" || ext == ".ipdb" || ext == ".iobj" ||
           ext == ".exe" || ext == ".dll" || ext == ".ilk" || ext == ".idb" ||
           ext == ".tlog" || ext == ".pch" || ext == ".suo" || ext == ".png" ||
           ext == ".jpg" || ext == ".zip";
}

static void scan_dir_recursive(
    const std::string& base_root,
    const std::string& rel_prefix,
    std::vector<std::string>& out_files,
    size_t max_files,
    int depth
) {
    if (depth > 8 || out_files.size() >= max_files) return;

    std::string search_path = rel_prefix.empty() ? (base_root + "\\*") : (base_root + "\\" + rel_prefix + "\\*");
    WIN32_FIND_DATAA ffd;
    HANDLE h_find = FindFirstFileA(search_path.c_str(), &ffd);
    if (h_find == INVALID_HANDLE_VALUE) return;

    std::vector<std::string> subdirs;
    do {
        std::string name = ffd.cFileName;
        if (name == "." || name == "..") continue;

        if (ffd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) {
            if (!should_skip_dir(name)) {
                subdirs.push_back(name);
            }
        } else {
            if (!should_skip_ext(name)) {
                std::string rel = rel_prefix.empty() ? name : (rel_prefix + "\\" + name);
                out_files.push_back(rel);
                if (out_files.size() >= max_files) break;
            }
        }
    } while (FindNextFileA(h_find, &ffd));
    FindClose(h_find);

    for (size_t i = 0; i < subdirs.size() && out_files.size() < max_files; i++) {
        std::string sub_rel = rel_prefix.empty() ? subdirs[i] : (rel_prefix + "\\" + subdirs[i]);
        scan_dir_recursive(base_root, sub_rel, out_files, max_files, depth + 1);
    }
}

void scan_workspace_files(const std::string& root_dir, std::vector<std::string>& out_files, size_t max_files) {
    out_files.clear();
    scan_dir_recursive(root_dir.empty() ? "." : root_dir, "", out_files, max_files, 0);
    std::sort(out_files.begin(), out_files.end(), [](const std::string& a, const std::string& b) {
        return to_lower_str(a) < to_lower_str(b);
    });
}

// Score fuzzy match: higher is better; < 0 means no match
static int score_fuzzy_match(const std::string& candidate, const std::string& query) {
    if (query.empty()) return 100 - (int)std::min<size_t>(90, candidate.size());

    std::string lc = to_lower_str(candidate);
    std::string lq = to_lower_str(query);

    // Exact basename or substring bonus
    size_t slash = lc.find_last_of("/\\");
    std::string base = (slash == std::string::npos) ? lc : lc.substr(slash + 1);

    if (base == lq) return 10000;
    if (base.rfind(lq, 0) == 0) return 5000 - (int)candidate.size();
    if (base.find(lq) != std::string::npos) return 3000 - (int)candidate.size();
    if (lc.find(lq) != std::string::npos) return 1500 - (int)candidate.size();

    // Sequential subsequence fuzzy match
    size_t qi = 0;
    int score = 200;
    int streak = 0;
    for (size_t ci = 0; ci < lc.size() && qi < lq.size(); ci++) {
        if (lc[ci] == lq[qi]) {
            qi++;
            streak++;
            score += 10 + streak * 5;
            if (ci == 0 || lc[ci - 1] == '/' || lc[ci - 1] == '\\' || lc[ci - 1] == '_' || lc[ci - 1] == '.') {
                score += 20; // word/path boundary bonus
            }
        } else {
            streak = 0;
        }
    }

    if (qi < lq.size()) return -1;
    return score - (int)std::min<size_t>(100, candidate.size());
}

void filter_fuzzy_files(const std::vector<std::string>& all_files, const std::string& query, std::vector<std::string>& out_matches, size_t limit) {
    typedef struct {
        int score;
        size_t idx;
    } scored_t;

    std::vector<scored_t> hits;
    hits.reserve(all_files.size());
    for (size_t i = 0; i < all_files.size(); i++) {
        int sc = score_fuzzy_match(all_files[i], query);
        if (sc >= 0) {
            hits.push_back({ sc, i });
        }
    }

    std::sort(hits.begin(), hits.end(), [&](const scored_t& a, const scored_t& b) {
        if (a.score != b.score) return a.score > b.score;
        return all_files[a.idx] < all_files[b.idx];
    });

    out_matches.clear();
    size_t take = std::min(limit, hits.size());
    for (size_t i = 0; i < take; i++) {
        out_matches.push_back(all_files[hits[i].idx]);
    }
}

