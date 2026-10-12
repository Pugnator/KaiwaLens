/// @file update_policy.hh
/// @brief Which systems KaiwaLens checks for a newer version of itself.
///
/// Windows only. The Linux package is updated by installing the new one
/// from kaiwalens.org, and the owner decided on 2026-10-01 that Linux has
/// no update route for now (spec 032 Clarifications; spec 026 T090-T093
/// and T108 withdrawn). The Mac developer build is built from the source
/// (spec 028 FR-015). A pure function, so a test can hold it per system.
#pragma once

#include "kaiwa/platform/session.hh"

namespace KaiwaUI
{

inline bool appUpdatesOfferedOn(Kaiwa::Platform::System system, bool packaged = false)
{
    return system == Kaiwa::Platform::System::Windows && !packaged;
}

} // namespace KaiwaUI
