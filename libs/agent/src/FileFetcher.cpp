#include "updraft/agent/FileFetcher.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Url.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace updraft::agent
{

using base::Fs;
namespace fs = std::filesystem;

namespace
{

// Whether the file at `path` is exactly the signed one (size first, so a different file costs no read).
bool matches(const std::string& path, const fleet::Fetch& f)
{
    std::error_code ec;
    if (fs::file_size(Fs::path(path), ec) != std::uintmax_t(f.size) || ec)
    {
        return false;
    }

    const auto digest = base::Sha256::file(path);

    return digest && base::Crypto::toHex(*digest) == f.sha256;
}

} // namespace

std::int64_t FileFetcher::nowSec()
{
    return std::chrono::duration_cast<std::chrono::seconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

ScriptRunner::Options FileFetcher::chunkOptions(const Options& options, std::function<void(ScriptChunk)> onChunk)
{
    ScriptRunner::Options otherOptions;
    otherOptions.maxOutput = options.maxOutput;
    otherOptions.lastSeq = options.lastSeq;
    otherOptions.onChunk = std::move(onChunk);

    return otherOptions;
}

FileFetcher::FileFetcher(io::HttpClient& http, io::Scheduler& scheduler, AgentConfig::Downloads config, Options options,
                         Host host)
    : m_scheduler(scheduler),
      m_config(std::move(config)),
      m_host(std::move(host)),
      m_downloads(http, scheduler),
      m_ticker(scheduler),
      m_chunkOptions(chunkOptions(options,
                                  [this](ScriptChunk c)
                                  {
                                      if (m_host.chunk)
                                      {
                                          m_host.chunk(c);
                                      }
                                  })),
      m_chunks(m_chunkOptions)
{
    DownloadManager::Options otherOptions = m_downloads.options();
    otherOptions.maxBytesPerSec = options.maxBytesPerSec;
    otherOptions.maxConcurrent = 1;
    otherOptions.retryMismatch =
        false; // the signed hash is wrong or the host serves another file: fetching it again will not help
    otherOptions.progressIntervalMs = 1000;

    m_downloads.setOptions(otherOptions);

    DownloadManager::Events ev;

    ev.progress = [this](const DownloadProgress& p)
    {
        onProgress(p);
    };

    ev.finished = [this](int, const std::string&)
    {
        line(m_fetch.name + ": verified, " + sizeText(m_fetch.size) + ", sha256 " + m_fetch.sha256);
        finish({ "applied", "", {}, m_fetch.size });
    };

    ev.failed = [this](int, const base::Error& e)
    {
        onFailed(e);
    };

    m_downloads.setEvents(std::move(ev));
    m_ticker.setRepeating(true);

    const auto callback = [this]
    {
        m_chunks.tick();
    };

    m_ticker.setCallback(callback);
}

FileFetcher::~FileFetcher()
{
    *m_alive = false;

    if (m_hasher.joinable())
    {
        m_hasher.join();
    }
}

std::string FileFetcher::refusal(const AgentConfig::Downloads& config, const fleet::Fetch& fetch)
{
    if (!config.enabled)
    {
        return "downloads-off";
    }

    const auto url = base::Url::parse(fetch.url);
    const std::string host = url ? url->host() : std::string();

    // an empty list allows nothing (DownloadManager would read it as "any host")
    if (host.empty() || std::ranges::find(config.hosts, host) == config.hosts.end())
    {
        return "host";
    }

    if (fetch.size > (std::int64_t(config.maxGib) << 30))
    {
        return "size";
    }

    return {};
}

std::string FileFetcher::sizeText(std::int64_t bytes)
{
    static const char* units[] = { "bytes", "KiB", "MiB", "GiB", "TiB" };
    double v = double(bytes);
    int u = 0;

    while (v >= 1024 && u < 4)
    {
        v /= 1024;
        ++u;
    }

    char buf[32];

    std::snprintf(buf, sizeof buf, u == 0 ? "%.0f %s" : "%.1f %s", v, units[u]);
    return buf;
}

void FileFetcher::start(const fleet::Fetch& fetch)
{
    m_fetch = fetch;
    m_ticker.start(std::chrono::milliseconds(1000));

    std::string err;
    if (!Fs::makeDirs(m_config.dir, &err))
    {
        finish({ "failed", "io", "cannot create the downloads folder", 0 });
        return;
    }

    if (Fs::existsAny(dest()))
    {
        checkExisting();
        return;
    }

    download();
}

// A file of that name is already there: the signed one (nothing to do) or another one (never replaced silently).
void FileFetcher::checkExisting()
{
    line(m_fetch.name + ": already in the downloads folder; checking it");

    std::weak_ptr<bool> alive = m_alive;

    auto work = [this, alive, path = dest(), f = m_fetch]
    {
        const bool same = matches(path, f);

        auto reportExisting = [this, alive, same]
        {
            if (const auto held = alive.lock(); held && *held)
            {
                onExisting(same);
            }
        };

        m_scheduler.post(std::move(reportExisting));
    };

    m_hasher = std::thread(std::move(work));
}

void FileFetcher::onExisting(bool same)
{
    if (m_hasher.joinable())
    {
        m_hasher.join();
    }

    if (same)
    {
        line(m_fetch.name + ": already present and verified, sha256 " + m_fetch.sha256);
        finish({ "applied", "present", {}, m_fetch.size });
        return;
    }

    line(m_fetch.name + ": a different file of that name is in the downloads folder; not replacing it", true);
    finish({ "failed", "exists", {}, 0 });
}

void FileFetcher::download()
{
    std::error_code ec;
    const auto part = fs::file_size(Fs::path(dest() + ".part"), ec);
    const std::int64_t have = ec ? 0 : std::int64_t(part);

    const std::int64_t free = Fs::freeBytes(m_config.dir);
    if (free >= 0 && free < m_fetch.size - have + kDiskMargin)
    {
        line(m_fetch.name + ": needs " + sizeText(m_fetch.size - have) + " but only " + sizeText(free) + " is free",
             true);
        finish({ "failed", "disk", {}, 0 });
        return;
    }

    DownloadRequest dr;
    dr.request.url = m_fetch.url;

    dr.request.setHeader("User-Agent", "updraft-agent");
    dr.request.timeoutMs = 30000;
    dr.destPath = dest();
    dr.expectedSize = m_fetch.size;
    dr.expectedSha256 = m_fetch.sha256;
    dr.allowedHosts = m_config.hosts; // never empty here: refusal() turned an empty list away

    const auto url = base::Url::parse(m_fetch.url);

    line("Downloading " + m_fetch.name + " (" + sizeText(m_fetch.size) + ") from " +
         (url ? url->host() : std::string()) + (have > 0 ? ", resuming at " + sizeText(have) : std::string()));
    m_id = m_downloads.enqueue(dr);

    if (m_id == 0)
    {
        finish({ "failed", "io", "the download could not start", 0 });
    }
}

void FileFetcher::onProgress(const DownloadProgress& p)
{
    const std::int64_t now = nowSec();

    if (m_lastLineAt >= 0 && now - m_lastLineAt < kProgressEverySec)
    {
        return;
    }

    m_lastLineAt = now;
    m_lastReceived = p.received;

    const int pct = m_fetch.size > 0 ? int(std::floor(100.0 * double(p.received) / double(m_fetch.size))) : 0;
    std::string text = m_fetch.name + ": " + sizeText(p.received) + " of " + sizeText(m_fetch.size) + " (" +
                       std::to_string(pct) + "%), " + sizeText(std::int64_t(p.bytesPerSec)) + "/s";

    if (p.attempt > 1)
    {
        text += ", attempt " + std::to_string(p.attempt);
    }

    line(text);
}

void FileFetcher::onFailed(const base::Error& e)
{
    if (m_paused && e.kind == base::Error::Kind::Cancelled)
    {
        return; // pause() stopped the transfer, not a failure
    }

    line(m_fetch.name + ": " + e.message, true);
    finish({ "failed", codeFor(e), e.message, m_lastReceived });
}

std::string FileFetcher::codeFor(const base::Error& e)
{
    using K = base::Error::Kind;

    if (e.kind == K::HashMismatch)
    {
        return "hash";
    }

    if (e.kind == K::SizeMismatch)
    {
        return "size";
    }

    if (e.kind == K::Io)
    {
        return "io";
    }

    if (e.kind == K::Cancelled)
    {
        return "cancelled";
    }

    if (e.kind == K::Http && e.message.find("not an allowed download host") != std::string::npos)
    {
        return "host";
    }

    return "network";
}

void FileFetcher::cancel()
{
    if (m_id == 0 || m_done)
    {
        return;
    }

    if (!m_paused)
    {
        m_downloads.cancel(m_id);
        return;
    } // keeps the .part file: a later fetch of the same file resumes it

    line(m_fetch.name + ": stopped while paused; the part already fetched is kept", true);
    finish({ "failed", "cancelled", "cancelled", m_lastReceived });
}

bool FileFetcher::pause()
{
    if (m_id == 0 || m_done || m_paused)
    {
        return false;
    }

    m_paused = true;
    m_downloads.cancel(m_id);

    std::error_code ec;
    const auto part = fs::file_size(Fs::path(dest() + ".part"), ec);

    line(m_fetch.name + ": paused at " + sizeText(ec ? 0 : std::int64_t(part)) + " of " + sizeText(m_fetch.size) +
         "; the part already fetched is kept");
    m_chunks.finish(); // the console shows why it went quiet at once
    return true;
}

bool FileFetcher::resume()
{
    if (!m_paused || m_done)
    {
        return false;
    }

    m_paused = false;
    m_lastLineAt = -1;
    line(m_fetch.name + ": resuming");
    m_chunks.finish();

    if (!m_downloads.resume(m_id))
    {
        finish({ "failed", "io", "the download could not resume", m_lastReceived });
    }

    return true;
}

void FileFetcher::line(const std::string& text, bool error)
{
    m_chunks.add(error ? "err" : "out", text + "\n");
    m_chunks.tick();
}

void FileFetcher::finish(Result r)
{
    if (m_done)
    {
        return;
    }

    m_done = true;
    m_ticker.stop();
    m_chunks.finish();

    if (m_host.done)
    {
        m_host.done(r);
    }
}

} // namespace updraft::agent
