// +--------------------------------------------------------------------------------------------------+
// | File:        Common.h                                                                            |
// | Description: What the parts of the engine work with: this computer, its settings and what is     |
// |              remembered.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Offer.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Catalogue.h"
#include "updraft/legacy/Commands.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/FileOrders.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/Membership.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/State.h"
#include "updraft/legacy/StateFile.h"
#include "updraft/legacy/Step.h"
#include "updraft/model/InstallerSpec.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Trust.h"

#include <map>
#include <memory>
#include <optional>
#include <string>

namespace updraft::legacy
{

// What the parts of the engine work with: this computer, its settings and what is remembered. The only one that saves
// the state.
struct Common
{
    Common(Host& computer, Config settings, std::string where);

    std::string machineId() const;
    bool nameMachine(std::string* why);      // makes an ID when neither the settings nor the computer have one
    std::string scopeId() const;             // what the trust file calls this machine: the agent's hash
    bool save(State next, std::string* why); // nothing changes unless it is on the disk
    bool canCheck(const InstallerSpec::Signer& signer, const std::string& extension) const; // who signed such a file
    static std::string when(base::TimePoint t); // in this computer's time: "2026-12-22 20:45"
    std::string fell() const; // why the client had to be opened again, "" = it hadn't, or a person quit it since
    void say(const std::string& what, const Product& product, const Offer& offer) const; // to the window
    static const base::Version& version();                                               // of this client

    bool hasFleet() const { return config.report.server.has_value(); }

    bool fleetPublishes() const; // what updates there are comes from its own server

    Host& host;
    Config config;
    std::string folder;
    StateFile file;
    State state;
    Trust trust;
    std::string trustRefused;     // why the newest trust file was not used; "" = it was
    std::optional<Policy> policy; // as last checked
    std::map<std::string, Offer> offers;
    Step step;                            // which of how many packages
    bool nothingYet = false;              // the last check found a fleet that has published nothing so far
    std::unique_ptr<Catalogue> catalogue; // from Engine::open() on
    std::string catalogueTrouble;
    std::map<std::string, std::string> accepted; // product -> the licence a signed command accepted, for this run
    std::unique_ptr<Membership> membership;      // null without a fleet server
    std::unique_ptr<Commands> commands;          // likewise
    std::unique_ptr<FileOrders> files;           // where people of the fleet may use this computer's files
    std::string fleetTrouble;
    bool automatic = false; // nobody asked for what runs now
    bool takesOver = false; // this client runs beside the one it is to replace
    bool handedOver = false;
};

} // namespace updraft::legacy
