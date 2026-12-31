#include "SelfServiceStart.h"

#include "updraft/agent/RestartKeeper.h"

#include "updraft/agent/SelfService.h"
#include "updraft/base/Json.h"
#include "updraft/base/Os.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/ManagedSystem.h"
#include "updraft/state/EventRecord.h"
#include "updraft/state/StateDb.h"

#include <utility>

namespace updraft::agent
{

void SelfServiceStart::start(const PartContext& c, std::unique_ptr<SelfService>& part, const Around& around)
{
    const auto& restarts = around.restarts;
    const auto& accounts = around.accounts;
    SelfService::Host host;

    host.setting = [&c](const std::string& key)
    {
        return c.db.setting(key);
    };

    host.keep = [&c](const std::string& key, const std::string& value)
    {
        c.db.setSetting(key, value);
    };

    host.tell = [&c](const std::string& event)
    {
        c.voice.event(event, base::Json::Object{});
    };

    host.restartPlanned = [&restarts]
    {
        return restarts && !restarts->view().isNull();
    };

    host.disks = around.disks;

    host.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    host.machine = around.machine ? around.machine : ManagedSystem::here();

    host.problems = [&c]
    {
        return problems(c.db);
    };

    const auto system = base::Platform::currentOs();
    const bool knows = system == base::Os::MacOS || system == base::Os::Linux ||
                       system == base::Os::Windows; // Haiku has one user, who may do everything

    host.rights.terms = knows ? around.terms.get() : nullptr;
    host.rights.can = c.config.accountsEnabled && around.mayChangeAccounts;

    host.rights.accounts = [&accounts](const auto& cancelled)
    {
        return accounts(cancelled)->read();
    };

    if (!c.config.report.url.empty())
    {
        host.help = [&c](const HelpRequest& r)
        {
            c.link.queue(
                base::Json().set("type", "help_request").set("machine", c.link.machine()).set("request", r.toJson()));
        };
    }

    part = std::make_unique<SelfService>(c.scheduler, c.config.selfService, std::move(host));

    if (c.config.report.url.empty())
    {
        part->alone();
    }
}

// Of Updraft's own history, never of the system's log.
std::vector<HelpRequest::Problem> SelfServiceStart::problems(const StateDb& db)
{
    std::vector<HelpRequest::Problem> out;

    for (const EventRecord& e : db.recentEvents(2000))
    {
        if (e.level == "info" || e.level == "debug" || !e.ts || e.message.empty())
        {
            continue;
        }

        out.push_back(HelpRequest::problemLine(base::Time::toIso(*e.ts),
                                               (e.product.empty() ? "" : e.product + ": ") + e.message));

        if (out.size() == HelpRequest::kProblems)
        {
            break;
        }
    }

    return out;
}

} // namespace updraft::agent
