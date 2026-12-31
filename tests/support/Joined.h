// +--------------------------------------------------------------------------------------------------+
// | File:        Joined.h                                                                            |
// | Description: A machine that has joined its fleet without a server: its key is where an agent     |
// |              looks for it.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// A machine that has joined its fleet, without a server: its key is in a state folder where an agent looks for it.
#include "Compare.h"
#include "Current.h"
#include "Main.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "updraft/agent_config/MachineIdentity.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/fleet/DesktopGrant.h"
#include "updraft/fleet/ManageGrant.h"
#include "updraft/fleet/RelayTicket.h"
#include "updraft/fleet/SessionGrant.h"
#include "updraft/fleet/SessionProof.h"
#include "updraft/fleet/TerminalGrant.h"
#include "Wait.h"

#include <memory>
#include <string>

namespace updraft::test
{

class Joined
{
public:
    // `before`: the key it had until it was renewed, `made`: when the present one was made.
    static std::unique_ptr<agent::MachineIdentity> in(const std::string& stateDir, const std::string& machine,
                                                      const base::Crypto::KeyPair& key, const std::string& before = {},
                                                      base::TimePoint made = base::Time::now(),
                                                      const std::string& realm = "test")
    {
        base::Json json = base::Json()
                              .set("format", 1)
                              .set("machine", machine)
                              .set("realm", realm)
                              .set("made", base::Time::toIso(made))
                              .set("key", base::Crypto::toBase64(key.secretKey));

        if (!before.empty())
        {
            json.set("before", base::Crypto::toBase64(before));
        }

        std::string why;

        REQUIRE_MESSAGE(base::Fs::makeDirs(stateDir), stateDir);
        REQUIRE_MESSAGE(base::Fs::writeFileAtomic(stateDir + agent::MachineIdentity::kFile, json.dump(),
                                                  base::Fs::Access::Private, &why),
                        why);

        auto me = std::make_unique<agent::MachineIdentity>(stateDir);

        REQUIRE_MESSAGE(me->load(&why), why);
        REQUIRE(me->belongsTo(machine));
        return me;
    }
};

} // namespace updraft::test
