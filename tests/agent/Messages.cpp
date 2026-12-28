#include "Messages.h"

#include "support/TestLoop.h"
#include "updraft/agent/MessageKeeper.h"

using namespace updraft;
using namespace updraft::agent;

void Messages::again()
{
    MessageKeeper::Host host;

    host.now = [this]
    {
        return now;
    };

    host.result = [this](const std::string& id, const std::string& o, const std::string& code)
    {
        results[id] = o + "/" + code;
    };

    host.save = [this](const std::string& s)
    {
        saved = s;
    };

    host.changed = [this]
    {
        ++changes;
    };

    keeper = std::make_unique<MessageKeeper>(test::TestLoop::loop(), std::move(host));
    keeper->resume(saved);
}
