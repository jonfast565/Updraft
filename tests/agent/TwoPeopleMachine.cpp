#include "TwoPeopleMachine.h"

#include "Fixture.h"
#include "Shell.h"
#include "support/Operator.h"

#include <chrono>
#include <functional>
#include <string>

void TwoPeopleMachine::publishTrust()
{
    auto& file = f.fleet.file;

    const auto matches = [&](const Account& a)
    {
        return a.id != f.publisher.id();
    };

    std::erase_if(file.accounts, matches);

    f.fleet.account(f.publisher.id()).may =
    {
        Right::kRelease, Right::kPolicy, Right::kEnroll
    }; // publishes and vouches for machines, and commands nothing

    for (const test::Operator* o : people)
    {
        f.fleet.enter(o->id(), Account::Kind::Person, o->rights(), o->label, o->pair);
    }

    file.twoPersonActions = needsTwo;
    ++file.serial;
    f.publishTrust();
}

bool TwoPeopleMachine::prepare()
{
    std::string why;

    if (!f.init())
    {
        return false;
    }

    publishTrust();
    f.publish("1.0.0", f.makePackage("1.0.0", { { "app.txt", "one" } }, &why));
    f.setPolicy(1, "1.0.0");
    cfg = f.config();
    cfg.report.state = false;
    cfg.report.commands = true;
    cfg.scripts.enabled = true;
    cfg.scripts.interpreters = { Shell::kName };
    me = Fixture::machineHash(cfg);
    log = f.root + "/ran.txt";
    return true;
}

bool TwoPeopleMachine::until(const std::function<bool()>& done, int ms)
{
    auto last = std::chrono::steady_clock::now() - std::chrono::seconds(1);

    const auto isDoneOrChecks = [&]
    {
        if (std::chrono::steady_clock::now() - last > std::chrono::milliseconds(100))
        {
            engine->checkNow();
            last = std::chrono::steady_clock::now();
        }

        return done();
    };

    return test::Wait::waitFor(isDoneOrChecks, ms);
}
