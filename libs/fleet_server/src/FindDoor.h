// +--------------------------------------------------------------------------------------------------+
// | File:        FindDoor.h                                                                          |
// | Description: Answers machines and consoles nearby that look for their fleet's server, over UDP   |
// |              (docs/finding-servers.md): where this one is, signed with its own key.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FleetTrust.h"
#include "MachineRegister.h"
#include "ServerApprover.h"
#include "updraft/discover/Answer.h"
#include "updraft/discover/Question.h"
#include "updraft/discover_net/AnswerDoor.h"

#include <mutex>
#include <optional>
#include <string>

// Answers machines and consoles nearby that look for their fleet's server, over UDP (docs/finding-servers.md): where
// this one is, signed with its own key. Each asker hears the address by which it reaches this computer, so a router
// that hands out another one tomorrow changes nothing. Who asks for another fleet hears nothing.
class FindDoor
{
public:
    struct Options
    {
        bool on = false;
        int port = updraft::discover::Question::kPort; // 0 = any free one
        std::string url; // the address of a proxy in front of this server, "" = this computer's own
    };

    // Where this server listens. Empty addresses and ports below 1 are doors that are shut.
    struct Doors
    {
        std::string bind;
        int port = 0;
        std::string certificate; // the TLS certificate's file, "" = no TLS: then only this computer hears of it
        std::string oldBind;
        int oldPort = 0; // for clients without TLS
    };

    static std::string problem(const Options& o); // "" = it can be used

    FindDoor(std::mutex& lock, FleetTrust& trust, ServerApprover& approver, MachineRegister& machines)
        : m_lock(lock),
          m_trust(trust),
          m_approver(approver),
          m_machines(machines)
    {}

    // "" or why nobody will find this server. It works all the same.
    std::string start(const Options& o, const Doors& doors);

    void stop() { m_door.stop(); }

    int port() const { return m_door.port(); } // 0 = off

private:
    using Asker = updraft::discover::AnswerDoor::Asker;

    struct Meant
    {
        updraft::certs::Certificate root;
        std::string code; // the hash of the code it asked with, "" = none
    };

    std::string answer(const updraft::discover::Question& question, const Asker& asker); // on the door's thread
    std::optional<Meant> meant(const updraft::discover::Question& question, updraft::base::TimePoint now) const;
    std::optional<updraft::discover::Place> placeFor(const Asker& asker) const;
    // The address for this asker of a door that listens at `bind`, "" = it can't get there.
    static std::string reach(const std::string& bind, const Asker& asker);
    static bool isLoopback(const std::string& bind);

    std::mutex& m_lock;
    FleetTrust& m_trust;
    ServerApprover& m_approver;
    MachineRegister& m_machines;
    Options m_opt;
    Doors m_doors;
    std::string m_tls; // what Place::tls says
    updraft::discover::AnswerDoor m_door;
};
