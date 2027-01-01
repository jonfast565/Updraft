// +--------------------------------------------------------------------------------------------------+
// | File:        Datagrams.h                                                                         |
// | Description: UDP, as far as finding a server needs it: one question to everybody on this         |
// |              network, and what comes back.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>

namespace updraft::legacy
{

// UDP, as far as finding a server needs it: one question to everybody on this network, and what comes back.
class UPDRAFT_LEGACY_EXPORT Datagrams
{
public:
    static constexpr std::size_t kMost = 1500; // bytes of one

    virtual ~Datagrams() = default;
    virtual bool shout(const std::string& text, int port) = 0; // to everybody
    virtual std::string next(int milliseconds) = 0;            // what came within this time, "" = nothing
};

} // namespace updraft::legacy
