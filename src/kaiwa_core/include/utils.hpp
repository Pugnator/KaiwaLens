#pragma once 
#include <string>
#include <cstdint>

constexpr uint32_t calculate_crc32(std::string_view data);
std::string getTempFileName();