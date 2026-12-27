#pragma once
// People of a throwaway fleet, and the trust file they are in, for the suites that sign commands.
#include "TestFleet.h"
#include "updraft/base/Json.h"
#include "updraft/fleet/CommandSigner.h"

#include <chrono>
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

class Operators
{
public:
    static TestFleet fleet(const std::vector<const Operator*>& people, const std::vector<std::string>& needsTwo = {},
                           base::TimePoint now = base::Time::now(), std::chrono::hours lasts = 90 * TestFleet::kDay)
    {
        TestFleet f(now);
        f.lasts = lasts;

        for (const Operator* p : people)
        {
            f.enter(p->id(), Account::Kind::Person, p->rights(), p->label, p->pair);
        }

        f.file.twoPersonActions = needsTwo;
        return f;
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

    // The envelope with these signatures, each by `by` over the payload, in this order. The command is the first one's unless it says so.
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
        fleet::CommandEnvelope e;
        e.payload = payload;

        for (const Operator* o : by)
        {
            e.signatures.push_back(*fleet::CommandSigner::signPayload(payload, o->pair.secretKey));
        }

        return e.dump();
    }

    // With the signature at `i` alone: what stripping amounts to.
    static std::string stripped(const std::string& envelope, std::size_t i = 0)
    {
        auto e = *fleet::CommandEnvelope::parse(envelope);
        e.signatures = { e.signatures[i] };
        return e.dump();
    }

    static fleet::Command script(std::int64_t serial, const std::string& machine, const std::string& body = "echo hi\n",
                                 const std::string& interpreter = "sh")
    {
        fleet::Command c;
        c.id = "cmd-" + std::to_string(serial);
        c.serial = serial;
        c.issued = base::Time::now() - std::chrono::seconds(30);
        c.expires = c.issued + std::chrono::hours(1);
        c.action = fleet::CommandAction::RunScript;
        c.script.interpreter = interpreter;
        c.script.body = body;
        c.machines = { machine };
        return c;
    }
};

} // namespace updraft::test
