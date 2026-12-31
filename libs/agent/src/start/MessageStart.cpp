#include "MessageStart.h"

#include "updraft/agent/MessageKeeper.h"
#include "updraft/base/Json.h"

#include <utility>

namespace updraft::agent
{

void MessageStart::start(const PartContext& c, std::unique_ptr<MessageKeeper>& part)
{
    const std::string saved = c.db.setting("messages.waiting");

    if (!c.config.messagesEnabled)
    {
        // turned off since
        const auto each = [&c](const std::string& id)
        {
            c.told->ended(id, "refused", "messages-off");
        };

        MessageKeeper::abandon(saved, each);
        c.db.setSetting("messages.waiting", {});
        return;
    }

    MessageKeeper::Host host;

    host.now = [&c]
    {
        return c.voice.now();
    };

    host.result = [&c](const std::string& id, const std::string& outcome, const std::string& code)
    {
        c.voice.record("info", {}, "command " + id + " (message): " + code);
        c.told->ended(id, outcome, code);

        c.link.flushSoon();
    };

    host.save = [&c](const std::string& state)
    {
        c.db.setSetting("messages.waiting", state);
    };

    host.changed = [&c]
    {
        c.voice.event("messagesChanged", base::Json::Object());
    };

    part = std::make_unique<MessageKeeper>(c.scheduler, std::move(host));

    if (!saved.empty())
    {
        part->resume(saved);
    }
}

} // namespace updraft::agent
