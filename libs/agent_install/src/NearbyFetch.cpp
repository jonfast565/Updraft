#include "updraft/agent_install/NearbyFetch.h"

#include "updraft/base/Fs.h"

#include <chrono>
#include <filesystem>
#include <utility>

namespace updraft::agent
{

using base::Fs;

NearbyFetch::NearbyFetch(io::HttpClient& http, io::Scheduler& scheduler, std::vector<std::string> peers, Pass pass,
                         Events events)
    : m_downloads(http, scheduler),
      m_peers(std::move(peers)),
      m_pass(std::move(pass)),
      m_events(std::move(events)),
      m_pace(scheduler)
{
    setLimits({});

    DownloadManager::Events downloads;

    downloads.progress = [this](const DownloadProgress& p)
    {
        if (p.id != m_id)
        {
            return;
        }

        m_received = p.received;

        if (m_events.progress)
        {
            m_events.progress(p);
        }
    };

    downloads.finished = [this](int id, const std::string&)
    {
        if (id == m_id)
        {
            onFinished();
        }
    };

    downloads.failed = [this](int id, const base::Error& error)
    {
        if (id == m_id)
        {
            onFailed(error.message);
        }
    };

    m_downloads.setEvents(std::move(downloads));
    m_pace.setRepeating(true);

    const auto callback = [this]
    {
        checkPace();
    };

    m_pace.setCallback(callback);
}

void NearbyFetch::setLimits(const Limits& l)
{
    m_limits = l;

    DownloadManager::Options options;
    options.maxAttempts = 1;
    options.retryMismatch = false;
    options.transferTimeoutMs = l.silenceMs;

    m_downloads.setOptions(options);
}

void NearbyFetch::start(Package package)
{
    cancel();
    m_package = std::move(package);
    m_next = 0;
    m_why.clear();
    askNext();
}

void NearbyFetch::cancel()
{
    m_pace.stop();

    if (!m_id)
    {
        return;
    }

    m_downloads.cancel(std::exchange(m_id, 0));
    clean();
}

void NearbyFetch::clean() const
{
    Fs::remove(partial());
    Fs::remove(partial() + ".part");
}

void NearbyFetch::askNext()
{
    clean(); // never continue another peer's bytes

    if (m_next >= m_peers.size())
    {
        m_pace.stop();
        return m_events.gaveUp(m_why);
    }

    const std::string path = "/package/" + m_package.sha256;
    const std::string pass = m_pass(path);

    if (pass.empty())
    {
        m_pace.stop();
        return m_events.gaveUp("this machine has no certificate of its fleet server yet");
    }

    DownloadRequest request;
    request.request.url = m_peers[m_next++] + path;

    request.request.setHeader("Authorization", pass);
    request.request.setHeader("User-Agent", "updraft-agent");
    request.request.direct = true;
    request.redirects = false;
    request.destPath = partial();
    request.expectedSize = m_package.size;
    request.expectedSha256 = m_package.sha256;
    m_received = m_atLastLook = 0;
    m_id = m_downloads.enqueue(request);
    m_pace.start(std::chrono::milliseconds(m_limits.paceMs));
}

void NearbyFetch::onFinished()
{
    m_id = 0;
    m_pace.stop();

    std::error_code ec;

    std::filesystem::rename(Fs::path(partial()), Fs::path(m_package.dest), ec);

    if (!ec)
    {
        return m_events.done(m_peers[m_next - 1]);
    }

    clean();
    m_events.gaveUp("cannot write " + m_package.dest);
}

void NearbyFetch::onFailed(const std::string& why)
{
    m_id = 0;
    m_why += (m_why.empty() ? "" : "; ") + m_peers[m_next - 1] + ": " + why;
    askNext();
}

void NearbyFetch::checkPace()
{
    if (!m_id)
    {
        return m_pace.stop();
    }

    const bool enough = m_received - m_atLastLook >= m_limits.minBytesPerPace;

    m_atLastLook = m_received;

    if (enough)
    {
        return;
    }

    m_downloads.cancel(std::exchange(m_id, 0));
    onFailed("too slow");
}

} // namespace updraft::agent
