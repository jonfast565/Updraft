#include "Rounds.h"

#include "fleet/FleetSide.h"
#include "software/AssignedKeeper.h"
#include "software/OwnWindow.h"
#include "software/ProductList.h"
#include "updraft/agent/ReportOutbox.h"

#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_run/OpenPrograms.h"
#include "updraft/base/Time.h"

#include <algorithm>
#include <utility>
#include <vector>

namespace updraft::agent
{

Rounds::Rounds(const Around& around)
    : m_config(around.config),
      m_access(around.access),
      m_voice(around.voice),
      m_scheduler(around.scheduler),
      m_parts(around.parts),
      m_fleet(around.fleet),
      m_software(around.software),
      m_selfUpdate(around.selfUpdate),
      m_policy(around.policy),
      m_installs(around.installs),
      m_releases(around.releases),
      m_timer(around.scheduler),
      m_openTimer(around.scheduler)
{
    const auto onCheckDue = [this]
    {
        checkDue();
    };

    m_timer.setCallback(onCheckDue);

    const auto onOpenAppsDue = [this]
    {
        watchOpenApps();
    };

    m_openTimer.setCallback(onOpenAppsDue);
}

void Rounds::begin()
{
    m_timer.start(std::chrono::milliseconds(m_config.startupDelayMs));
    m_releases->start();
    m_openTimer.start(m_software->window().usually());
}

void Rounds::checkDue()
{
    if (PackageRunner* packages = m_parts.packages ? m_parts.packages->runner() : nullptr)
    {
        packages->upkeep(base::Time::now());
    }

    if (!m_paused)
    {
        checkNow();
    }

    scheduleNext();
}

void Rounds::waitForClosing()
{
    m_software->window().bringBack();
    m_openTimer.start(m_software->window().checkEvery());
}

void Rounds::settled()
{
    if (m_software->window().due())
    {
        m_openTimer.start(m_software->window().checkEvery()); // it closed for the version that runs now
    }

    if (m_started)
    {
        m_installs->pump();
    }

    if (std::exchange(m_checkWhenSettled, false))
    {
        checkNow();
    }
}

// A check that began after the hint has found what it was about; one that is under way may have looked too early. Every
// check ends with a report.
void Rounds::hinted(std::optional<std::chrono::steady_clock::time_point> check)
{
    if (!check || m_policy->began() > *check || m_selfUpdate->holding())
    {
        return m_fleet->link().outbox().flushFresh();
    }

    if (m_policy->checking())
    {
        m_policy->lookAgain();
    }
    else
    {
        checkNow();
    }
}

void Rounds::checkSoon()
{
    const auto check = [this]
    {
        checkNow();
    };

    m_scheduler.post(check);
}

bool Rounds::metered() const
{
    return m_config.deferOnMetered && m_access.metered && m_access.metered();
}

void Rounds::scheduleNext()
{
    double base = m_config.checkIntervalMinutes * 60000.0;

    // Waiting for an unmetered network: look again soon rather than a whole interval later. (A maintenance window or a
    // schedule needs no network: the due timer wakes the agent when it opens.)
    if (deferralReason() == "metered connection")
    {
        base = std::min(base, 15 * 60000.0);
    }

    const double j = m_config.jitterPercent / 100.0;
    const double factor = 1.0 + std::uniform_real_distribution<double>(-1.0, 1.0)(m_random) * j;

    m_timer.start(std::chrono::milliseconds(std::int64_t(std::min<double>(base * factor, 2.0e9))));
}

void Rounds::setPaused(bool p)
{
    m_paused = p;
    m_voice.changed();
}

void Rounds::checkNow()
{
    if (m_selfUpdate->holding())
    {
        m_checkWhenSettled = true; // the other parts of Updraft would otherwise wait a whole interval for their update
        return;
    }

    if (m_policy->checking() || !m_started)
    {
        return;
    }

    m_software->products().lookAgain();
    m_policy->check();
}

std::string Rounds::deferralReason() const
{
    if (m_paused)
    {
        return "paused";
    }

    if (!m_config.maintenanceWindow.contains(m_voice.now()))
    {
        return "outside the maintenance window";
    }

    if (metered())
    {
        return "metered connection";
    }

    return {};
}

bool Rounds::downloadsBlocked() const
{
    return m_paused || metered();
}

// Looks for an application that kept its update waiting and is closed now.
void Rounds::watchOpenApps()
{
    const auto waiting = [this](const ProductConfig& pc)
    {
        return m_releases->pending(pc.name).reason() == "in-use";
    };

    const auto closed = [&](const ProductConfig& pc)
    {
        return waiting(pc) && !OpenPrograms::under(m_releases->pending(pc.name).text("app"));
    };

    const std::vector<ProductConfig> all = m_software->products().all();

    if (!busy() && !downloadsBlocked() && std::ranges::any_of(all, closed))
    {
        reevaluate();
    }

    m_software->window().bringBack();

    if (std::ranges::any_of(all, waiting) || m_software->window().due())
    {
        m_openTimer.start(m_software->window().checkEvery());
    }
}

void Rounds::reevaluate()
{
    if (!m_started || m_policy->checking() || m_selfUpdate->holding())
    {
        return;
    }

    const auto stored = m_policy->stored();
    if (stored && stored->refusal(m_config.minPolicySerial, m_voice.now()).empty())
    {
        apply(*stored);
    }
}

void Rounds::apply(const Policy& policy)
{
    const std::string deferral = deferralReason();

    if (!deferral.empty() && deferral != "paused" && deferral != m_lastDeferral)
    {
        m_voice.log("info", {}, "automatic installs deferred: " + deferral);
    }

    m_lastDeferral = deferral;

    const bool blocked = downloadsBlocked();

    m_software->products().refresh(); // a grant ends by itself

    m_releases->apply(policy, deferral, blocked);

    if (PackageProducts* products = m_parts.packages ? m_parts.packages->products() : nullptr)
    {
        products->setProducts(m_software->products().ofSystem());

        const auto fleet = [this](const ProductConfig& pc)
        {
            return m_releases->context(pc);
        };

        products->apply(policy, fleet, { deferral, m_voice.now(), m_config.checkIntervalMinutes });
    }

    m_software->assigned().follow();
    m_releases->arm();
    m_fleet->report();
}

bool Rounds::busy() const
{
    return m_installs->busy() || m_policy->checking();
}

void Rounds::idleWhenDone()
{
    if (!busy())
    {
        m_voice.idle();
    }
}

} // namespace updraft::agent
