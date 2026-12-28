// +--------------------------------------------------------------------------------------------------+
// | File:        SealedScripts.h                                                                     |
// | Description: Seals a test's script for given machines, or for machines whose keys nobody has.    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// Scripts as they travel: sealed for the machines they are for.
#include "Compare.h"
#include "Current.h"
#include "Main.h"
#include "Operator.h"
#include "Operators.h"
#include "Rows.h"
#include "Skip.h"
#include "Suite.h"
#include "Teardowns.h"
#include "Test.h"
#include "updraft/base/Crypto.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/CommandAction.h"
#include "updraft/model/SealedOutput.h"
#include "updraft/sealed_script/ScriptSealer.h"
#include "Wait.h"

#include <string>
#include <vector>

namespace updraft::test
{

class SealedScripts
{
public:
    using Machine = sealed_script::ScriptSealer::Machine;

    // `c` with its account set, for these machines, the one with `secret` and `people` (public keys).
    static fleet::Command of(const fleet::Command& c, const std::vector<Machine>& machines, const std::string& secret,
                             const std::vector<std::string>& people = {})
    {
        const auto sealed = sealed_script::ScriptSealer::seal(c, machines, people, secret);

        REQUIRE_MESSAGE(sealed.command, sealed.error);
        return *sealed.command;
    }

    // For suites where nobody opens it: machines of the same names with keys that nobody has.
    static fleet::Command unread(const fleet::Command& c, const std::string& secret)
    {
        std::vector<Machine> all;

        for (const std::string& m : c.machines.empty() ? std::vector<std::string>{ std::string(32, 'a') } : c.machines)
        {
            all.push_back({ m, base::Crypto::generateKeyPair().publicKey });
        }

        return of(c, all, secret);
    }

    // What a machine prints while such a script runs, and how it ended, as reports; `readers`: who signed it.
    struct Ran
    {
        std::string command;
        std::string machine;
        std::string secret;
        std::vector<std::string> readers;
        std::int64_t seq = 0;

        base::Json says(const std::string& stream, const std::string& text)
        {
            const SealedOutput::Place at
            {
                command,
                machine,
                ++seq
            };

            const auto sign = [this](std::string_view t)
            {
                return Signature::make(DocumentKind::Output, t, secret)->signature;
            };

            const std::string data = SealedOutput::seal(at, stream, text, readers, sign, SealedLetter::random());

            REQUIRE(!data.empty());
            return base::Json()
                .set("type", "command_output")
                .set("machine", machine)
                .set("command", command)
                .set("seq", seq)
                .set("stream", SealedOutput::kStream)
                .set("data", data);
        }

        base::Json ends(const std::string& outcome)
        {
            return says(SealedOutput::kEnd, base::Json().set("outcome", outcome).dump());
        }
    };

    // Signed as its author would send it; a script that nobody opens.
    static std::string sign(fleet::Command c, const Operator& by)
    {
        c.account = by.id();
        return Operators::sign(c.action == fleet::CommandAction::RunScript ? unread(c, by.pair.secretKey) : c, by);
    }
};

} // namespace updraft::test
