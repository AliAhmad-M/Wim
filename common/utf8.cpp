#include "utf8.hpp"

int utf8_seq_len(unsigned char lead) {
    if (lead < 0x80) return 1;
    if ((lead & 0xE0) == 0xC0) return 2;
    if ((lead & 0xF0) == 0xE0) return 3;
    if ((lead & 0xF8) == 0xF0) return 4;
    return 1;
}

uint32_t utf8_decode_at(const std::string& s, int byte_idx, int& out_len) {
    int n = (int)s.size();
    if (byte_idx < 0 || byte_idx >= n) {
        out_len = 0;
        return 0;
    }

    unsigned char b0 = (unsigned char)s[byte_idx];
    if (b0 < 0x80) {
        out_len = 1;
        return b0;
    }

    int expected = utf8_seq_len(b0);
    if (expected == 1 || byte_idx + expected > n) {
        out_len = 1;
        return 0xFFFD;
    }

    for (int k = 1; k < expected; k++) {
        if (((unsigned char)s[byte_idx + k] & 0xC0) != 0x80) {
            out_len = 1;
            return 0xFFFD;
        }
    }

    out_len = expected;
    if (expected == 2) {
        return ((uint32_t)(b0 & 0x1F) << 6) |
               (uint32_t)((unsigned char)s[byte_idx + 1] & 0x3F);
    }
    if (expected == 3) {
        return ((uint32_t)(b0 & 0x0F) << 12) |
               ((uint32_t)((unsigned char)s[byte_idx + 1] & 0x3F) << 6) |
               (uint32_t)((unsigned char)s[byte_idx + 2] & 0x3F);
    }
    return ((uint32_t)(b0 & 0x07) << 18) |
           ((uint32_t)((unsigned char)s[byte_idx + 1] & 0x3F) << 12) |
           ((uint32_t)((unsigned char)s[byte_idx + 2] & 0x3F) << 6) |
           (uint32_t)((unsigned char)s[byte_idx + 3] & 0x3F);
}

std::string utf8_encode_cp(uint32_t cp) {
    std::string out;
    if (cp < 0x80) {
        out += (char)cp;
    } else if (cp < 0x800) {
        out += (char)(0xC0 | (cp >> 6));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += (char)(0xE0 | (cp >> 12));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    } else if (cp <= 0x10FFFF) {
        out += (char)(0xF0 | (cp >> 18));
        out += (char)(0x80 | ((cp >> 12) & 0x3F));
        out += (char)(0x80 | ((cp >> 6) & 0x3F));
        out += (char)(0x80 | (cp & 0x3F));
    }
    return out;
}

int utf8_cp_width(uint32_t cp) {
    if (cp < 32 || (cp >= 0x7F && cp < 0xA0)) return 1; // rendered as '?' placeholder

    // Common zero-width combining blocks
    if ((cp >= 0x0300 && cp <= 0x036F) ||
        (cp >= 0x1AB0 && cp <= 0x1AFF) ||
        (cp >= 0x1DC0 && cp <= 0x1DFF) ||
        (cp >= 0x20D0 && cp <= 0x20FF) ||
        (cp >= 0xFE00 && cp <= 0xFE0F) ||
        (cp >= 0xFE20 && cp <= 0xFE2F) ||
        cp == 0x200B || cp == 0x200C || cp == 0x200D || cp == 0xFEFF) {
        return 0;
    }

    // East Asian Wide / Fullwidth & Emoji blocks
    if (cp >= 0x1100 && (
        cp <= 0x115F ||
        cp == 0x2329 || cp == 0x232A ||
        (cp >= 0x2E80 && cp <= 0xA4CF && cp != 0x303F) ||
        (cp >= 0xAC00 && cp <= 0xD7A3) ||
        (cp >= 0xF900 && cp <= 0xFAFF) ||
        (cp >= 0xFE10 && cp <= 0xFE19) ||
        (cp >= 0xFE30 && cp <= 0xFE6F) ||
        (cp >= 0xFF00 && cp <= 0xFF60) ||
        (cp >= 0xFFE0 && cp <= 0xFFE6) ||
        (cp >= 0x1F300 && cp <= 0x1FAFF) ||
        (cp >= 0x20000 && cp <= 0x3FFFD))) {
        return 2;
    }

    return 1;
}

int utf8_snap_left(const std::string& s, int byte_idx) {
    int n = (int)s.size();
    if (n == 0 || byte_idx <= 0) return 0;
    if (byte_idx >= n) return n;

    int start = byte_idx;
    int steps = 0;
    while (start > 0 && steps < 3 && (((unsigned char)s[start] & 0xC0) == 0x80)) {
        start--;
        steps++;
    }
    return start;
}

int utf8_prev_idx(const std::string& s, int byte_idx) {
    if (s.empty() || byte_idx <= 0) return 0;
    int cur = (byte_idx > (int)s.size()) ? (int)s.size() : byte_idx;
    cur--;
    return utf8_snap_left(s, cur);
}

int utf8_next_idx(const std::string& s, int byte_idx) {
    int n = (int)s.size();
    if (byte_idx < 0) return 0;
    if (byte_idx >= n) return n;

    int snapped = utf8_snap_left(s, byte_idx);
    int len = 1;
    utf8_decode_at(s, snapped, len);
    if (len < 1) len = 1;
    int nxt = snapped + len;
    return (nxt > n) ? n : nxt;
}

int utf8_last_char_idx(const std::string& s) {
    if (s.empty()) return 0;
    return utf8_prev_idx(s, (int)s.size());
}

