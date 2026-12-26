#define _CRT_SECURE_NO_WARNINGS

#include "rle.hpp"
#include <stdio.h>

void rle_encode(const std::string& src, std::string& result) {
    result.clear();

    if (src.empty()) {
        return;
    }

    size_t i = 0;
    size_t len = src.length();

    while (i < len) {
        char current = src[i];
        size_t count = 1;

        while (i + count < len && src[i + count] == current) {
            count++;
        }

        result += current;
        result += '|';

        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%zu", count);
        result += buffer;
        result += '|';

        i += count;
    }
}

void rle_decode(const std::string& src, std::string& result) {
    result.clear();

    if (src.empty()) {
        return;
    }

    size_t i = 0;
    size_t len = src.length();

    while (i < len) {
        char current = src[i++];

        // Verify valid RLE delimiter; if malformed, fallback safely to raw text
        if (i >= len || src[i] != '|') {
            result = src;
            return;
        }
        i++; // skip opening '|'

        size_t count = 0;
        bool has_digits = false;
        while (i < len && src[i] >= '0' && src[i] <= '9') {
            has_digits = true;
            count = count * 10 + (size_t)(src[i] - '0');
            if (count > (1u << 24)) {
                // Guard against corrupted huge counts
                result = src;
                return;
            }
            i++;
        }

        if (!has_digits || i >= len || src[i] != '|') {
            result = src;
            return;
        }
        i++; // skip closing '|'

        result.append(count, current);
    }
}