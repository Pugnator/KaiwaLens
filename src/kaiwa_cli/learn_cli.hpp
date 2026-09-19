#pragma once
/// @file learn_cli.hpp
/// @brief Entry point for the `kaiwa_cli learn` daily run.

#include <cstdint>
#include <string>

/// Deal and play one day's batch of new words, or simulate many days.
/// @param levels  "N5", "5", or a list "5,4,3" — tried in that order.
/// @param seed    0 = derived from how many words are already met.
/// @param autoDays > 0 simulates that many days headless and prints what the
///                ordering bought, without touching the progress file.
/// @return 0 on success, 1 when the dictionaries are missing, 2 on bad input.
int runLearn(const std::string &levels, int count, uint32_t seed, const std::string &progressPath, int autoDays);
