#pragma once
#include <string>

void rle_encode(const std::string& src, std::string& result);
void rle_decode(const std::string& src, std::string& result);