#define _CRT_SECURE_NO_WARNINGS

#include "rle.hpp"
#include <stdio.h>

void rle_encode(const std::string& src, std::string& result) {
    result.clear();

    if (src.empty()) {
        return;
    }

    int i = 0;
    int len = (int)src.length();

    while (i < len) {
        char current = src[i];
        int count = 1;

        // Count consecutive occurrences
        while (i + count < len && src[i + count] == current) {
            count++;
        }

        // Add character, delimiter, count, delimiter
        result += current;
        result += '|';

        char buffer[20];
        sprintf(buffer, "%d", count);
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

    int i = 0;
    int len = (int)src.length();

    while (i < len) {
        // Read character
        if (i >= len) break;
        char current = src[i++];

        // Skip delimiter
        if (i < len && src[i] == '|') i++;

        // Read the count
        int count = 0;
        while (i < len && src[i] >= '0' && src[i] <= '9') {
            count = count * 10 + (src[i] - '0');
            i++;
        }

        // Skip delimiter
        if (i < len && src[i] == '|') i++;

        // Write character 'count' times
        for (int k = 0; k < count; k++) {
            result += current;
        }
    }
}