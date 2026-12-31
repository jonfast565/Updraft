#include "updraft/agent/FetchDesk.h"

#include "updraft/agent_config/AgentConfig.h"

#include "updraft/base/Json.h"
#include "updraft/state/StateDb.h"

#include <cstddef>
#include <optional>
#include <utility>
#include <vector>

namespace updraft::agent
{

namespace
{

constexpr const char* kActive = "fetch.active"; // with the last output number, so that the numbering goes on
constexpr const char* kQueue = "fetch.queue";

} // namespace

FetchDesk::FetchDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler, Host host)
    : m_config(config),
      m_db(db),
      m_http(http),
      m_scheduler(scheduler),
      m_host(std::move(host))
{}

std::string FetchDesk::refusal(const fleet::Fetch& fetch) const
{
    if (const std::string why = FileFetcher::refusal(m_config.downloads, fetch); !why.empty())
    {
        return why;
    }

    return m_fetcher && m_waiting.full() ? "busy" : "";
}

FileFetcher::Result FetchDesk::refused(const std::string& why)
{
    return { "refused", why, "the machine's download settings changed", 0 };
}

void FetchDesk::start(const std::string& command, const fleet::Fetch& fetch)
{
    if (m_fetcher)
    {
        return wait(command, fetch);
    }

    m_host.record("command " + command + ": fetching " + fetch.name);
    run(command, fetch, 0);
}

// One output line says that it waits, and the numbering goes on from it when its turn comes.
void FetchDesk::wait(const std::string& command, const fleet::Fetch& fetch)
{
    const std::string ahead = std::to_string(m_waiting.size() + 1);

    m_waiting.push({ command, fetch, 1 });
    save();
    m_host.log("command " + command + ": " + fetch.name + " waits behind " + ahead + " fetch(es)");
    m_host.chunk(command,
                 { 1, "out", "queued: " + fetch.name + " starts after " + ahead + " download(s) ahead of it\n" });
}

void FetchDesk::next()
{
    if (m_fetcher)
    {
        return;
    }

    std::optional<QueuedFetch> chosen;

    while ((chosen = m_waiting.next()))
    {
        const std::string why = FileFetcher::refusal(m_config.downloads, chosen->fetch);

        if (why.empty())
        {
            break;
        }

        m_host.ended(chosen->command, refused(why));
    }

    save();

    if (!chosen)
    {
        return;
    }

    m_host.log("command " + chosen->command + ": fetching " + chosen->fetch.name + " (its turn in the queue)");
    m_host.started(chosen->command);
    run(chosen->command, chosen->fetch, chosen->seq);
}

void FetchDesk::drop(const std::string& command)
{
    m_waiting.remove(command);
    save();
    m_host.ended(command, { "failed", "cancelled", "stopped before it started", 0 });
}

void FetchDesk::save()
{
    m_db.setSetting(kQueue, m_waiting.empty() ? std::string() : m_waiting.toJson());
}

void FetchDesk::remember(const std::string& command, const fleet::Fetch& fetch, std::int64_t seq)
{
    m_db.setSetting(kActive, base::Json()
                                 .set("command", command)
                                 .set("name", fetch.name)
                                 .set("url", fetch.url)
                                 .set("sha256", fetch.sha256)
                                 .set("size", fetch.size)
                                 .set("seq", seq)
                                 .dump());
}

void FetchDesk::run(const std::string& command, const fleet::Fetch& fetch, std::int64_t lastSeq)
{
    remember(command, fetch, lastSeq);

    FileFetcher::Options options;
    options.maxBytesPerSec = m_config.maxBytesPerSec;
    options.maxOutput = std::size_t(m_config.scripts.maxOutputKib) * 1024;
    options.lastSeq = lastSeq;

    FileFetcher::Host host;

    host.chunk = [this, command, fetch](const ScriptChunk& c)
    {
        m_host.chunk(command, c);
        remember(command, fetch, c.seq);
    };

    host.done = [this, command](const FileFetcher::Result& r)
    {
        ended(command, r);
    };

    m_fetcher = std::make_unique<FileFetcher>(m_http, m_scheduler, m_config.downloads, options, std::move(host));
    m_command = command;
    m_fetcher->start(fetch);
}

void FetchDesk::ended(const std::string& command, const FileFetcher::Result& result)
{
    m_db.setSetting(kActive, {});
    m_command.clear();
    m_host.ended(command, result);

    // called from inside the fetcher's own events: it goes away once they have returned, and the next one starts
    auto path = [this, done = m_fetcher.get()]
    {
        if (done && m_fetcher.get() != done)
        {
            return;
        }

        m_fetcher.reset();
        next();
    };

    m_scheduler.post(std::move(path));
}

void FetchDesk::resume()
{
    std::vector<std::string> dropped;

    m_waiting = FetchQueue::fromJson(m_db.setting(kQueue), &dropped);

    for (const std::string& command : dropped) // a saved entry that does not read back still ends
    {
        if (!command.empty())
        {
            m_host.ended(command, { "failed", "state", "the saved queue entry could not be read", 0 });
        }
    }

    const auto saved = base::Json::parse(m_db.setting(kActive));

    if (!saved || !saved->isObject())
    {
        return next();
    }

    fleet::Fetch fetch;
    fetch.name = (*saved)["name"].asString();
    fetch.url = (*saved)["url"].asString();
    fetch.sha256 = (*saved)["sha256"].asString();
    fetch.size = (*saved)["size"].integer().value_or(0);

    const std::string command = (*saved)["command"].asString();

    const std::string why = FileFetcher::refusal(m_config.downloads, fetch);
    if (!why.empty() || !fleet::Fetch::validName(fetch.name))
    {
        return ended(command, refused(why)); // the owner has since turned it off
    }

    m_host.log("command " + command + ": resuming the fetch of " + fetch.name);
    run(command, fetch, (*saved)["seq"].integer().value_or(0));
}

} // namespace updraft::agent
