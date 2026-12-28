// +--------------------------------------------------------------------------------------------------+
// | File:        JoinFile.h                                                                          |
// | Description: The settings file of a fleet, as somebody chooses it to join: whether it is one,    |
// |              and what they have to compare.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <string_view>

namespace updraft::legacy
{

// The settings file of a fleet, as somebody chooses it to join: whether it is one, and what they have to compare.
struct UPDRAFT_LEGACY_EXPORT JoinFile
{
    std::string problem;     // "" = it can be joined with
    std::string server;      // where it reports to
    std::string fingerprint; // of the root certificate, in groups of four

    static JoinFile read(std::string_view text);

    std::string question() const { return "Is this the fingerprint they gave you? " + fingerprint; }
};

} // namespace updraft::legacy
