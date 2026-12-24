#pragma once
#include "Test.h"
#include "updraft/agent/MachineIdentity.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"

namespace updraft::test {

// Gives the agent with this state folder a key, as if it had joined: for suites where it reports to a stand-in that looks at no signature.
struct JoinedElsewhere {
    JoinedElsewhere(const std::string &stateDir, const std::string &machine)
    {
        const std::string some(32, 'a');
        std::string why;
        agent::MachineIdentity id(stateDir);
        REQUIRE_MESSAGE(base::Fs::makeDirs(stateDir), stateDir);
        const auto code = EnrolCode::from(base::Crypto::randomBytes(EnrolCode::kHalf), base::Crypto::generateKeyPair().secretKey);
        REQUIRE_MESSAGE((id.load(&why) && id.join(*code, machine, &why) && id.accepted(base::Json().set("realm", some), machine, &why)), why);
    }
};

} // namespace updraft::test
