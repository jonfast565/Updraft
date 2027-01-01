// +--------------------------------------------------------------------------------------------------+
// | File:        PapersCall.h                                                                        |
// | Description: Asks a server for its fleet's trust file, for somebody who knows the root already.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/FleetPapers.h"
#include "updraft/discover/Place.h"

#include <optional>
#include <string>

namespace updraft::fleet_find
{

// Asks a server for its fleet's trust file, for somebody who knows the root already.
class PapersCall
{
public:
    static std::optional<discover::FleetPapers> ask(const discover::Place& place, const std::string& home);

private:
    static constexpr int kTimeoutMs = 10000;
};

} // namespace updraft::fleet_find
