#pragma once

#include <stdint.h>
#include <string>

// Expected byte length of a UTF-8 sequence starting with `lead` (1..4)
int utf8_seq_len(unsigned char lead);

// Decode UTF-8 codepoint at `byte_idx`; writes actual consumed byte count (1..4) to `out_len`
uint32_t utf8_decode_at(const std::string& s, int byte_idx, int& out_len);

// Encode a Unicode codepoint (U+0000 .. U+10FFFF) into UTF-8 bytes
std::string utf8_encode_cp(uint32_t cp);

// Terminal cell width of a Unicode codepoint (0, 1, or 2 columns)
int utf8_cp_width(uint32_t cp);

// Snap an arbitrary byte index backward to the start of its UTF-8 codepoint
int utf8_snap_left(const std::string& s, int byte_idx);

// Byte index of the previous UTF-8 codepoint before `byte_idx` (0 if at start)
int utf8_prev_idx(const std::string& s, int byte_idx);

// Byte index of the next UTF-8 codepoint after `byte_idx` ((int)s.size() if at end)
int utf8_next_idx(const std::string& s, int byte_idx);

// Byte index of the last UTF-8 codepoint in `s` (0 if empty)
int utf8_last_char_idx(const std::string& s);

