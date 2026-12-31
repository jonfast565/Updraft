// +--------------------------------------------------------------------------------------------------+
// | File:        Vouching.h                                                                          |
// | Description: Somebody of a throwaway fleet vouches for a machine that joined its server, as the  |
// |              console does.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Somebody of a throwaway fleet vouches for a machine that joined its server, as the console does it.
#include "Operator.h"
#include "TestFleet.h"
#include "TestMachines.h"
#include "TestUtil.h"
#include "updraft/certs/MachineVouch.h"

#include <string>

namespace updraft::test
{

class Vouching
{
public:
    // Waits until the machine has joined, then vouches for its key, and for `name`, as `who`, whose account has to have
    // the right `enroll`. Returns that key.
    static std::string by(TestFleet fleet, const Operator& who, FleetServer& server, const std::string& machine,
                          const std::string& name = {})
    {
        std::string key;
        std::string why;

        UPDRAFT_TRY(!(key = TestMachines::keyOf(server, machine)).empty(), 20000);

        const auto mine = certs::Certificate::parse(fleet.account(who.id()).certificates.back().x509, &why);

        REQUIRE_MESSAGE(mine, why);

        const std::string vouch =
            certs::MachineVouch::make(machine, key, name, *mine, who.pair.secretKey, base::Time::now());

        REQUIRE(!vouch.empty());
        TestMachines::vouch(server, machine, vouch);
        return key;
    }
};

} // namespace updraft::test
