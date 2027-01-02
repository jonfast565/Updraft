#include "AccountStart.h"

#include "updraft/agent/MachineReports.h"
#include "updraft/base/Time.h"
#include "updraft/machine_care/AccountSystem.h"
#include "updraft/machine_care/AdminTerms.h"
#include "updraft/machine_facts/ThisBoot.h"

#include <utility>

namespace updraft::agent
{

std::unique_ptr<AccountKeeper> AccountStart::makeKeeper(const PartContext& c, const AccountKeeper::Make& system,
                                                        const std::unique_ptr<MachineReports>& reports)
{
    const std::string kRunning = "accounts.running";

    const auto each = [&c](const std::string& id)
    {
        c.told->ended(id, "failed", "interrupted");
    };

    AccountKeeper::abandon(c.db.setting(kRunning), each);
    c.db.setSetting(kRunning, {});

    AccountKeeper::Host host;

    host.save = [&c, kRunning](const std::string& ids)
    {
        c.db.setSetting(kRunning, ids);
    };

    host.result = [&c, &reports](const std::string& id, const AccountSystem::Outcome& o)
    {
        c.voice.record(o.outcome == "applied" ? "info" : "warn", {},
                       "command " + id + " (local-account): " + o.outcome +
                           (o.code.empty() ? "" : " (" + o.code + ")"));
        c.told->ended(id, o.outcome, o.code);

        reports->accountsChanged();
    };

    return std::make_unique<AccountKeeper>(c.scheduler, std::move(host), system);
}

std::unique_ptr<AdminTerms> AccountStart::makeTerms(const PartContext& c,
                                                    const std::unique_ptr<AccountKeeper>& accounts,
                                                    std::function<void()> changed)
{
    const std::string kTerms = "accounts.terms";
    AdminTerms::Host terms;

    terms.now = []
    {
        return base::Time::now();
    };

    terms.boot = &ThisBoot::now;

    terms.accounts = [&accounts]() -> AccountKeeper&
    {
        return *accounts;
    };

    terms.save = [&c, kTerms](const std::string& state)
    {
        c.db.setSetting(kTerms, state);
    };

    terms.record = [&c](const std::string& level, const std::string& text)
    {
        c.voice.record(level, {}, text);
    };

    terms.changed = std::move(changed);

    return std::make_unique<AdminTerms>(c.scheduler, std::move(terms), c.db.setting(kTerms));
}

} // namespace updraft::agent
