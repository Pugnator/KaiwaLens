/**
 * @file ac_session.hpp
 * @brief Deterministic StudySession: sort + seeded Fisher-Yates shuffle.
 */

#ifndef AC_SESSION_HPP
#define AC_SESSION_HPP

#include <nihongo/anki/ac_types.h>
#include "ac_store.hpp"
#include <cstdint>
#include <string>

namespace Anki
{

    /**
     * Retrieves study items and applies deterministic shuffle.
     *
     * @param store       Store to query.
     * @param config      Session configuration (seed, limit, filters).
     * @param outCount    Output: number of items returned.
     * @return            Heap-allocated array of AcStudyItem (caller frees via
     *                    ac_free_items). NULL if no items.
     */
    AcStudyItem *getSessionItems(AcStore &store, const AcSessionConfig &config,
                                 int *outCount);

} // namespace Anki

#endif // AC_SESSION_HPP
