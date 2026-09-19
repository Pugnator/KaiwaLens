#pragma once
/// @file proto_cli.hpp
/// @brief Entry point for the `kaiwa_cli proto` prototype lab.

#include <cstdint>
#include <string>

/// Play or self-play one of the GAME_RESEARCH prototypes.
/// @return 0 on success, 3 when self-play found a stall.
int runProtoLab(const std::string &gameName, uint32_t seed, int players, int worldSize, int maxFreq,
                int autoGames, int targetDegree);
