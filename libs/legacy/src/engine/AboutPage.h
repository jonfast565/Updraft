// +--------------------------------------------------------------------------------------------------+
// | File:        AboutPage.h                                                                         |
// | Description: The facts about this computer that its window lists.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "HelpDesk.h"
#include "OwnComputer.h"

#include <string>
#include <utility>
#include <vector>

namespace updraft::legacy
{

// The facts about this computer that its window lists.
class AboutPage
{
public:
    using Facts = std::vector<std::pair<std::string, std::string>>;

    AboutPage(Common& common, OwnComputer& ownComputer, HelpDesk& helpDesk);

    std::vector<std::pair<std::string, std::string>> facts() const; // about this machine, name and value

private:
    void addSchedules(Facts* out) const;
    void addDetails(Facts* out) const; // of the computer
    void addFleet(Facts* out) const;   // its server, and what that may do here
    void addCommands(Facts* out) const;
    void addCatalogue(Facts* out) const; // the software's

    Common& m_common;
    OwnComputer& m_ownComputer;
    HelpDesk& m_helpDesk;
};

} // namespace updraft::legacy
