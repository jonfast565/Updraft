// +--------------------------------------------------------------------------------------------------+
// | File:        Operator.h                                                                          |
// | Description: A person of a test fleet: a new key pair, a name and the actions they may approve.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Crypto.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/fleet/Rights.h"

#include <cstring>
#include <string>
#include <vector>

namespace updraft::test
{

struct Operator
{
    base::Crypto::KeyPair pair = base::Crypto::generateKeyPair();
    std::string label;
    std::vector<std::string> actions; // "run-script", without "command:"

    Operator(std::string l, std::vector<std::string> a)
        : label(std::move(l)),
          actions(std::move(a))
    {}

    std::string fingerprint() const { return KeyFingerprint::of(pair.publicKey); }

    std::string id() const { return "p-" + fingerprint().substr(0, 12); }

    std::vector<std::string> rights() const
    {
        std::vector<std::string> out;

        for (const std::string& a : actions)
        {
            out.push_back("command:" + a);
        }

        return out;
    }

    // Every command a person may sign, and publishing.
    static Operator everything(const std::string& label = {})
    {
        Operator o(label, {});

        for (const auto& e : fleet::Rights::table())
        {
            if (e.person)
            {
                o.actions.push_back(fleet::CommandCodec::actionName(e.action));
            }
        }

        return o;
    }
};

} // namespace updraft::test
