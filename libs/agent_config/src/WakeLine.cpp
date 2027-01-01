#include "updraft/agent_config/WakeLine.h"

#include <algorithm>
#include <utility>

namespace updraft::agent
{

using std::chrono::milliseconds;

std::string WakeLine::urlFor(const std::string& reportUrl)
{
    const std::string end = "/v1/report";

    return reportUrl.ends_with(end) ? reportUrl.substr(0, reportUrl.size() - end.size()) + "/v1/live" : std::string();
}

WakeLine::WakeLine(io::Scheduler& scheduler, std::unique_ptr<io::HttpClient> http, Settings settings, Hooks hooks)
    : m_http(std::move(http)),
      m_settings(std::move(settings)),
      m_hooks(std::move(hooks)),
      m_timer(scheduler),
      m_line(scheduler, *m_http,
             [this]
             {
                 live::Line::Options options;
                 options.url = m_settings.url;
                 options.authorization = m_settings.authorization;
                 options.userAgent = m_settings.userAgent;
                 options.transports = m_settings.transports;
                 options.retry = m_settings.retry;
                 options.longestRetry = m_settings.longestRetry;

                 return options;
             }(),
             {
                 m_hooks.fields,
                 [this](const live::Topics& topics, milliseconds after)
                 {
                     told(topics, after);
                 },
                 [this](bool up)
                 {
                     heard(up);
                 },
                 {},
                 [this]
                 {
                     heard(false);
                 },
                 m_hooks.allowed
             })
{
    m_line.watch({ "commands", "settings", "help", "trust", "updates" });

    const auto callback = [this]
    {
        m_waking = true;
        m_before = seen();
        m_hooks.wake(m_updates);
    };

    m_timer.setCallback(callback);
}

void WakeLine::told(const live::Topics& topics, milliseconds after)
{
    if (topics.contains("updates"))
    {
        m_updates = Clock::now();
    }

    if (m_waking)
    {
        m_again = true;
    }
    else
    {
        wakeIn(after);
    }
}

void WakeLine::heard(bool there) const
{
    if (m_hooks.heard)
    {
        m_hooks.heard(there);
    }
}

void WakeLine::again()
{
    m_failures = 0;
    m_notBefore = {};
    m_line.again();
}

// Not before the time that earlier wakes without a result have earned.
void WakeLine::wakeIn(milliseconds delay)
{
    m_timer.start(std::max(delay, std::chrono::duration_cast<milliseconds>(m_notBefore - Clock::now())));
}

void WakeLine::reported(bool taken)
{
    if (!std::exchange(m_waking, false))
    {
        return;
    }

    const bool nothingNew = taken && seen() == m_before;
    if (taken && !nothingNew)
    {
        m_failures = 0;
    }
    else
    {
        wakeLater();
    }

    const bool again = std::exchange(m_again, false);

    if (taken && !again)
    {
        m_updates.reset();
    }

    if (!taken || again)
    {
        wakeIn(milliseconds(0));
    }
}

void WakeLine::wakeLater()
{
    const double wait = std::min(double(m_settings.retry.count()) * double(1 << std::min(m_failures++, 12)),
                                 double(m_settings.longestRetry.count()));

    m_notBefore =
        Clock::now() + milliseconds(std::int64_t(wait * std::uniform_real_distribution<double>(0.5, 1.5)(m_random)));
}

} // namespace updraft::agent
