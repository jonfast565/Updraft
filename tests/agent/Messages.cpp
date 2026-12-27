#include "Messages.h"

#include "support/TestLoop.h"
#include "updraft/agent/MessageKeeper.h"

using namespace updraft;
using namespace updraft::agent;

void Messages::again()
{
    MessageKeeper::Host h;
    h.now = [this]
    {
        return now;
    };

    h.result = [this](const std::string& id, const std::string& o, const std::string& code)
    {
        results[id] = o + "/" + code;
    };

    h.save = [this](const std::string& s)
    {
        saved = s;
    };

    h.changed = [this]
    {
        ++changes;
    };

    keeper = std::make_unique<MessageKeeper>(test::TestLoop::loop(), std::move(h));
    keeper->resume(saved);
}
