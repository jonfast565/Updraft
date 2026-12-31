// +--------------------------------------------------------------------------------------------------+
// | File:        HelpDesk.h                                                                          |
// | Description: For whoever sits at the computer: how it is, and asking for help.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "updraft/model/FleetAdvice.h"

#include <string>
#include <utility>
#include <vector>

namespace updraft::legacy
{

// For whoever sits at the computer: how it is, and asking for help.
class HelpDesk
{
public:
    using Facts = std::vector<std::pair<std::string, std::string>>;

    explicit HelpDesk(Common& common);

    std::vector<FleetAdvice::Item>
    attention() const; // what this computer needs: disks that are nearly full, and rules it fails
    // For whoever sits there (self_service).
    bool askForHelp(const std::string& subject, const std::string& note, std::string* why);
    void addHealth(Facts* out) const;
    void addHelp(Facts* out) const;

    bool asksForHelp() const { return m_common.hasFleet() && m_common.config.selfService.help; }

private:
    Common& m_common;
};

} // namespace updraft::legacy
