#include "updraft/agent/WakeLine.h"

#include <algorithm>
#include <utility>

namespace updraft::agent {

using std::chrono::milliseconds;

std::string WakeLine::urlFor(const std::string &reportUrl)
{
    const std::string end = "/v1/report";
    return reportUrl.ends_with(end) ? reportUrl.substr(0, reportUrl.size() - end.size()) + "/v1/wait" : std::string();
}

WakeLine::WakeLine(io::Scheduler &scheduler, std::unique_ptr<io::HttpClient> http, Settings settings, Hooks hooks)
    : m_http(std::move(http)), m_settings(std::move(settings)), m_hooks(std::move(hooks)), m_timer(scheduler) {}

void WakeLine::ask()
{
    if (m_hooks.allowed && !m_hooks.allowed()) return askIn(std::chrono::minutes(5));
    m_seen = seen();
    m_asked = Clock::now();
    io::HttpRequest r;
    r.method = "POST";
    r.url = m_settings.url;
    r.setHeader("Content-Type", "application/json");
    r.setHeader("User-Agent", m_settings.userAgent);
    if (!m_settings.token.empty()) r.setHeader("Authorization", "Bearer " + m_settings.token);
    r.timeoutMs = int(m_settings.hold.count());
    r.body = m_seen;
    auto reply = std::make_shared<std::pair<int, std::string>>();
    io::HttpClient::Handlers h;
    h.onResponse = [reply](const io::HttpResponse &a) { reply->first = a.status; return true; };
    h.onData = [reply](std::string_view chunk) { reply->second.append(chunk); return reply->second.size() <= 4096; };
    h.onDone = [this, reply](const base::Error *) { answered(reply->first, reply->second); };
    m_call = m_http->send(std::move(r), std::move(h));
}

void WakeLine::answered(int status, const std::string &body)
{
    const auto o = status == 200 ? base::Json::parse(body) : std::nullopt;
    if (o && (*o)["wake"].asBool(false)) {
        m_waking = true;
        m_timer.setCallback(m_hooks.wake);
        // the server spreads the machines out when it wakes many
        return m_timer.start(milliseconds(std::clamp<std::int64_t>((*o)["after_ms"].asInt(), 0, 30000)));
    }
    if (status == 404 || status == 405) return askIn(std::chrono::hours(1));   // a server from before there was this
    if (status != 200 && Clock::now() - m_asked >= std::min(m_settings.healthy, m_settings.hold)) {
        m_failures = 0;
        return askIn(milliseconds(std::int64_t(random(0, 1000))));
    }
    failed();
}

// Asking again with nothing changed would bring the same answer at once, so that counts as a failure.
void WakeLine::reported(bool taken)
{
    if (!std::exchange(m_waking, false)) return;
    m_timer.stop();
    if (!taken || seen() == m_seen) return failed();
    m_failures = 0;
    ask();
}

void WakeLine::failed()
{
    const double wait = double(m_settings.retry.count()) * double(1 << std::min(m_failures++, 12));
    askIn(milliseconds(std::int64_t(std::min(wait, double(m_settings.longestRetry.count())) * random(0.5, 1.5))));
}

void WakeLine::askIn(milliseconds delay)
{
    m_timer.setCallback([this] { ask(); });
    m_timer.start(delay);
}

} // namespace updraft::agent
