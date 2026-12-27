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
    RestartKeeper::Host h;
    h.now = [this]
    {
        return now;
    };

    h.boot = [this]
    {
        return boot;
    };

    h.restart = [this]
    {
        ++restarts;
        return refuses;
    };

    h.busy = [this]
    {
        return busy;
    };

    h.line = [this](const std::string&, std::int64_t seq, const std::string& t)
    {
        REQUIRE(seq == ++lines);
        output += t;
    };

    h.result = [this](const std::string& id, const std::string& o, const std::string& code, const std::string&)
    {
        results[id] = o + "/" + code;
    };

    h.save = [this](const std::string& s)
    {
        saved = s;
    };

    h.changed = [] {};
    keeper = std::make_unique<RestartKeeper>(test::TestLoop::loop(), config, isRoot, std::move(h));

    if (!saved.empty())
    {
        keeper->resume(saved);
    }
}
