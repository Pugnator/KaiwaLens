/**
 * @file jmdict_sense.hh
 * @brief One sense of a JMdict entry, as `senses_by_id` returns it.
 *
 * Its own header for the reason antonym_ref.hh gives: both
 * nihongo/jmdict_search.hh and dict_search.hh return a vector of these.
 */
#pragma once

#include <string>
#include <vector>

namespace Search
{
struct JmdictSense
{
    std::vector<std::string> glosses; ///< the English glosses, in JMdict's order
    std::vector<std::string> info;    ///< JMdict's notes on the sense (s_inf); empty when none
};
} // namespace Search
