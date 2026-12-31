// +--------------------------------------------------------------------------------------------------+
// | File:        ChosenSoftware.h                                                                    |
// | Description: The software portal's side: what the catalogue offers this computer, choosing it,   |
// |              removing it and asking for it.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Installs.h"
#include "OfferFinder.h"
#include "SoftwareRemoval.h"
#include "updraft/fleet/Command.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/SoftwareStatus.h"
#include "updraft/model/AssignedSoftware.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/SoftwareOffer.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// The software portal's side: what the catalogue offers this computer, choosing it, removing it and asking for it. The
// agent has the same in libs/agent/src/Software.cpp, and both follow SoftwareOffer.
class ChosenSoftware
{
public:
    ChosenSoftware(Common& common, OfferFinder& offerFinder, Installs& installs, SoftwareRemoval& softwareRemoval);

    bool managed(const std::string& id) const; // the settings name it
    void enlist(const std::string& id);        // a chosen one is a product like any other
    bool choose(const std::string& id, bool fleet, std::string* why);
    void dropFailedChoices();
    AssignedSoftware::Items assigned() const;
    bool held() const;                                    // nothing installs by itself now
    std::string assignedWhy(const std::string& id) const; // why it isn't installed now, "" = it is
    // What the fleet puts on this computer (AssignedSoftware): installs what is missing, a few times at most.
    void followAssigned();
    // What the catalogue offers here, and what was chosen from it. Needs a check.
    std::vector<SoftwareStatus> software() const;
    void fetchIcons();                                 // of what it offers
    bool get(const std::string& id, std::string* why); // chosen from now on, and kept up to date
    bool ask(const std::string& id, const std::string& note, std::string* why); // of whoever looks after the fleet
    bool remove(const std::string& id, std::string* why);
    Commands::Outcome orderedAway(const fleet::Command& command);

private:
    void keepAssigned(const std::string& id); // it is here: from now on it is the fleet's choice
    void putAssigned(const std::string& id);
    SoftwareOffer::Facts offerFacts(const std::string& id, std::string* version) const;
    std::string targetOf(const std::string& id, const Grant& grant,
                         std::string* version) const; // "" or why there is none to install now
    void addOffered(const Catalog& catalog, std::vector<SoftwareStatus>* out) const;
    SoftwareStatus softwareOf(const std::string& id) const;
    void describe(SoftwareStatus* status, const Catalog::Package& package) const; // as the catalogue does

    Common& m_common;
    OfferFinder& m_offerFinder;
    Installs& m_installs;
    SoftwareRemoval& m_softwareRemoval;
};

} // namespace updraft::legacy
