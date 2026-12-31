#include "AdminTermsBench.h"

#include "support/Test.h"
#include "support/TestLoop.h"
#include "updraft/machine_care/AdminTerms.h"

using namespace updraft;
using namespace updraft::agent;

void AdminTermsBench::start()
{
    terms.reset();
    keeper.reset();

    const auto keepResult = [this](const std::string& id, const AccountSystem::Outcome& o)
    {
        results[id] = o.outcome + ' ' + o.code;
    };

    const auto ignoreList = [](const std::string&) {};

    const auto makeSystem = [this](const auto&)
    {
        return std::make_unique<Computer::System>(pc);
    };

    keeper = std::make_unique<AccountKeeper>(test::TestLoop::loop(), AccountKeeper::Host
    {
        keepResult,
        ignoreList
    },
                                             makeSystem);

    AdminTerms::Host host;

    host.now = [this]
    {
        return now;
    };

    host.boot = [this]
    {
        return boot;
    };

    host.accounts = [this]() -> AccountKeeper&
    {
        return *keeper;
    };

    host.save = [this](const std::string& s)
    {
        saved = s;
    };

    host.changed = [] {};

    host.record = [this](const std::string&, const std::string& text)
    {
        history.push_back(text);
    };

    terms = std::make_unique<AdminTerms>(test::TestLoop::loop(), std::move(host), saved);
}

std::string AdminTermsBench::give(const std::string& who, int forMinutes)
{
    std::string said;

    const auto automatic = [&](const AdminTerms::Outcome& o)
    {
        said = o.outcome + ' ' + o.code;
    };

    terms->give({ who, forMinutes, "ahead", {}, "a printer" }, {}, automatic);
    UPDRAFT_TRY(!said.empty(), 10000);
    return said;
}
