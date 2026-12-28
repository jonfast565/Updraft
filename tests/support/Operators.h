// +--------------------------------------------------------------------------------------------------+
// | File:        Operators.h                                                                         |
// | Description: Makes a test fleet, or its trust, out of a list of people and their rights.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Operator.h"
#include "TestFleet.h"
#include "updraft/fleet/CommandSigner.h"

#include <chrono>
#include <string>
#include <vector>

// People of a throwaway fleet, and the trust file they are in, for the suites that sign commands.
namespace updraft::test
{

class Operators
{
public:
    static TestFleet fleet(const std::vector<const Operator*>& people, const std::vector<std::string>& needsTwo = {},
                           base::TimePoint now = base::Time::now(), std::chrono::hours lasts = 90 * TestFleet::kDay)
    {
        TestFleet testFleet(now);
        testFleet.lasts = lasts;

        for (const Operator* p : people)
        {
            testFleet.enter(p->id(), Account::Kind::Person, p->rights(), p->label, p->pair);
        }

        testFleet.file.twoPersonActions = needsTwo;
        return testFleet;
    }

    static Trust trust(const std::vector<const Operator*>& people, const std::vector<std::string>& needsTwo = {},
                       base::TimePoint now = base::Time::now())
    {
        return fleet(people, needsTwo, now).trust();
    }

    static std::string sign(fleet::Command c, const Operator& by)
    {
        c.account = by.id();
        return fleet::CommandSigner::sign(c, by.pair.secretKey);
    }

    // The envelope with these signatures, each by `by` over the payload, in this order. The command is the first one's
    // unless it says so.
    static std::string envelope(fleet::Command c, const std::vector<const Operator*>& by)
    {
        c.needsTwo = true;

        if (c.account.empty())
        {
            c.account = by.front()->id();
        }

        return envelopeOf(fleet::CommandCodec::encode(c), by);
    }

    static std::string envelopeOf(const std::string& payload, const std::vector<const Operator*>& by)
    {
        fleet::CommandEnvelope commandEnvelope;
        commandEnvelope.payload = payload;

        for (const Operator* o : by)
        {
            commandEnvelope.signatures.push_back(*fleet::CommandSigner::signPayload(payload, o->pair.secretKey));
        }

        return commandEnvelope.dump();
    }

    // With the signature at `i` alone: what stripping amounts to.
    static std::string stripped(const std::string& envelope, std::size_t i = 0)
    {
        auto parsedEnvelope = *fleet::CommandEnvelope::parse(envelope);
        parsedEnvelope.signatures = { parsedEnvelope.signatures[i] };

        return parsedEnvelope.dump();
    }

    static fleet::Command script(std::int64_t serial, const std::string& machine, const std::string& body = "echo hi\n",
                                 const std::string& interpreter = "sh")
    {
        fleet::Command command;
        command.id = "cmd-" + std::to_string(serial);
        command.serial = serial;
        command.issued = base::Time::now() - std::chrono::seconds(30);
        command.expires = command.issued + std::chrono::hours(1);
        command.action = fleet::CommandAction::RunScript;
        command.script.interpreter = interpreter;
        command.script.body = body;
        command.machines = { machine };

        return command;
    }
};

} // namespace updraft::test
