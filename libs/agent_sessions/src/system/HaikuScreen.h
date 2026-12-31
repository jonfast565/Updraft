// +--------------------------------------------------------------------------------------------------+
// | File:        HaikuScreen.h                                                                       |
// | Description: Haiku: it has no sessions to start something in.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ScreenSession.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Haiku: it has no sessions to start something in.
class HaikuScreen : public ScreenSession
{
public:
    bool holds(const ipc::Peer&) const override { return false; }

    std::vector<std::string> appPlaces() const override
    {
        return { "/../window/bin/updraft", "/updraft", "/../updraft/updraft" };
    }

    std::string startFor(const std::string&, const std::vector<std::string>&) const override
    {
        return "not on this system";
    }

    std::vector<std::string> helperPlaces() const override { return {}; }

    std::string startHelper(const std::string&, const std::string&) const override { return "not on this system"; }

    std::string pressAttention() const override { return "not on this system"; }

    void lock() const override {}
};

} // namespace updraft::agent
