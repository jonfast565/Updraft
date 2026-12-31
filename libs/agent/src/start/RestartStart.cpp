#include "RestartStart.h"

#include "updraft/agent/RestartKeeper.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"

#include <utility>

namespace updraft::agent
{

void RestartStart::start(const PartContext& c, std::unique_ptr<RestartKeeper>& part, const Restarter& restarter)
{
    const std::string saved = c.db.setting("restart.plan");

    if (!c.config.restart.enabled)
    {
        // turned off since: what was planned ends here
        if (!saved.empty())
        {
            const auto each = [&c](const std::string& id)
            {
                c.told->ended(id, "refused", "restart-off");
            };

            RestartKeeper::abandon(saved, each);
        }

        c.db.setSetting("restart.plan", {});
        return;
    }

    RestartKeeper::Host host;

    host.now = [&c]
    {
        return c.voice.now();
    };

    host.boot = restarter.boot;
    host.restart = restarter.restart;

    host.busy = [&c]
    {
        return c.work->inTheWay();
    };

    host.line = [&c](const std::string& id, std::int64_t seq, const std::string& text)
    {
        c.voice.record("info", {}, "command " + id + " (restart): " + base::Text::trimmed(text));
        c.told->output(id, { seq, "out", text });
    };

    host.result =
        [&c](const std::string& id, const std::string& outcome, const std::string& code, const std::string& detail)
    {
        c.voice.record(outcome == "applied" ? "info" : "warn", {},
                       "command " + id + " (restart): " + outcome + " (" + code + ")" +
                           (detail.empty() ? "" : ": " + detail));
        c.told->ended(id, outcome, code);
    };

    host.save = [&c](const std::string& state)
    {
        c.db.setSetting("restart.plan", state);
    };

    host.changed = [&c, &part]
    {
        c.voice.event("restartChanged", base::Json().set("restart", part ? part->view() : base::Json()));
    };

    part = std::make_unique<RestartKeeper>(c.scheduler, c.config.restart, restarter.root, std::move(host));

    if (!saved.empty())
    {
        part->resume(saved);
    }
}

} // namespace updraft::agent
