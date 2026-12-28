#include "RestartRig.h"

#include "support/TestLoop.h"
#include "support/TestUtil.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/agent/CommandTarget.h"
#include "updraft/agent/RestartKeeper.h"

using namespace updraft;
using namespace updraft::agent;

void RestartRig::again()
{
    RestartKeeper::Host host;

    host.now = [this]
    {
        return now;
    };

    host.boot = [this]
    {
        return boot;
    };

    host.restart = [this]
    {
        ++restarts;
        return refuses;
    };

    host.busy = [this]
    {
        return busy;
    };

    host.line = [this](const std::string&, std::int64_t seq, const std::string& t)
    {
        REQUIRE(seq == ++lines);
        output += t;
    };

    host.result = [this](const std::string& id, const std::string& o, const std::string& code, const std::string&)
    {
        results[id] = o + "/" + code;
    };

    host.save = [this](const std::string& s)
    {
        saved = s;
    };

    host.changed = [] {};
    keeper = std::make_unique<RestartKeeper>(test::TestLoop::loop(), config, isRoot, std::move(host));

    if (!saved.empty())
    {
        keeper->resume(saved);
    }
}
