// +--------------------------------------------------------------------------------------------------+
// | File:        TwoPeopleMachine.h                                                                  |
// | Description: The people of a fleet that wants two of them for scripts, one of its machines, and  |
// |              a file that grows by a line each time a script runs.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Fixture.h"
#include "Shell.h"
#include "support/Operator.h"
#include "support/Operators.h"
#include "support/SealedScripts.h"
#include "support/TestUtil.h"
#include "TestEngine.h"
#include "updraft/base/Fs.h"

#include <functional>
#include <memory>
#include <string>
#include <vector>

// The people of a fleet that wants two of them for scripts, one of its machines, and a file that grows by a line each
// time a script runs.
struct TwoPeopleMachine
{
    test::Operator alex
    {
        "Alex from IT",
        { "run-script", "install", "pause", "resume" }
    };
    test::Operator sam
    {
        "Sam",
        { "run-script", "install" }
    };
    test::Operator kim
    {
        "Kim",
        { "check-now" }
    };
    test::Operator lee
    {
        "Lee",
        { "run-script" }
    };
    test::Operator stranger
    {
        "",
        { "run-script" }
    };
    std::vector<const test::Operator*> people{ &alex, &sam, &kim, &lee };
    std::vector<std::string> needsTwo{ "run-script" };
    Fixture f;
    AgentConfig cfg;
    std::string me;
    std::string log;
    base::Crypto::KeyPair key = base::Crypto::generateKeyPair(); // the machine's
    std::unique_ptr<TestEngine> engine;

    // The next trust file says what `people` and `cosign` are now. The machine finds it at its update source.
    void publishTrust();

    bool prepare();

    void start()
    {
        std::string err;

        engine.reset();
        engine = std::make_unique<TestEngine>(cfg);
        REQUIRE_MESSAGE(engine->start(&err), err);
    }

    // Encrypted for this machine and whoever may sign it second; `by` is its author, Alex if nobody is named.
    fleet::Command script(std::int64_t serial, const std::string& word, const test::Operator* by = nullptr) const
    {
        const test::Operator& author = by ? *by : alex;
        fleet::Command command = test::Operators::script(serial, me, Shell::append(word, log), Shell::kName);
        command.account = author.id();

        return test::SealedScripts::of(command, { { me, key.publicKey } }, author.pair.secretKey,
                                       { alex.pair.publicKey, sam.pair.publicKey, lee.pair.publicKey });
    }

    std::string ran() const { return base::Fs::existsAny(log) ? test::readAll(log) : std::string(); }

    // Polls the server every 100 ms, as the agent does at each check, until `done` or the time is up.
    bool until(const std::function<bool()>& done, int ms = 15000);

    void poll(int ms)
    {
        const auto done = []
        {
            return false;
        };

        (void)until(done, ms);
    }
};
