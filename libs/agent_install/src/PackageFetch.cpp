#include "updraft/agent_install/PackageFetch.h"

#include "updraft/agent_install/CachedFile.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Url.h"
#include "updraft/base/Version.h"
#include "updraft/package/Delta.h"

#include <utility>

namespace updraft::agent
{

PackageFetch::PackageFetch(io::HttpClient& http, io::Scheduler& scheduler, StateDb& db, std::int64_t maxBytesPerSec,
                           Host host)
    : m_http(http),
      m_scheduler(scheduler),
      m_host(std::move(host)),
      m_downloads(http, scheduler, &db)
{
    auto options = m_downloads.options();
    options.maxBytesPerSec = maxBytesPerSec;

    m_downloads.setOptions(options);
    m_downloads.setRequestFactory(m_host.requestUrl);

    DownloadManager::Events events;

    events.progress = [this](const DownloadProgress& download)
    {
        onProgress(download);
    };

    events.finished = [this](int id, const std::string&)
    {
        onFinished(id);
    };

    events.failed = [this](int id, const base::Error& error)
    {
        onFailed(id, error);
    };

    m_downloads.setEvents(std::move(events));
}

void PackageFetch::askNearby(std::vector<std::string> peers, NearbyFetch::Pass pass)
{
    m_nearby = std::make_unique<NearbyFetch>(m_http, m_scheduler, std::move(peers), std::move(pass), nearbyEvents());
}

NearbyFetch::Events PackageFetch::nearbyEvents()
{
    NearbyFetch::Events events;

    events.progress = [this](const DownloadProgress& p)
    {
        if (!m_askingNearby)
        {
            return;
        }

        m_host.progress(
            p.total > 0 ? double(p.received) / double(p.total) : 0, "Downloading " + m_name + " from a machine nearby",
            base::Json().set("bytes", double(p.received)).set("total", double(p.total)).set("rate", p.bytesPerSec));
    };

    events.done = [this](const std::string& peer)
    {
        if (!std::exchange(m_askingNearby, false))
        {
            return;
        }

        m_host.log("info", "package downloaded from " + peer);
        m_host.got();
    };

    events.gaveUp = [this](const std::string& why)
    {
        if (!std::exchange(m_askingNearby, false))
        {
            return;
        }

        m_host.log("info", "not from a machine nearby (" + why + ")");
        fromSource();
    };

    return events;
}

void PackageFetch::start(Order order)
{
    m_order = std::move(order);
    m_name = m_order.artifact.url.empty() ? m_order.artifact.asset : nameOf(m_order.artifact.url);
    m_deltaPath.clear();
    m_id = 0;
    m_stopped = false;
    m_askingNearby = m_nearby && !m_order.artifact.external();

    if (!m_askingNearby)
    {
        return fromSource();
    }

    m_host.progress(0, "Asking the machines nearby for " + m_name, {});
    m_nearby->start({ m_order.artifact.sha256, m_order.artifact.size, m_order.path });
}

void PackageFetch::fetch(const DownloadRequest& request, const std::string& name)
{
    m_name = name;
    m_deltaPath.clear();
    m_askingNearby = false;
    m_host.progress(0, "Downloading " + name, {});
    enqueue(request);
}

void PackageFetch::enqueue(const DownloadRequest& request)
{
    m_stopped = false;
    m_id = m_downloads.enqueue(request);
}

void PackageFetch::fromSource()
{
    if (!delta())
    {
        whole();
    }
}

// When the manifest lists a delta from the version that is installed, the package for that version is still in the
// cache, and the delta is smaller than the whole package, only the difference is fetched.
bool PackageFetch::delta()
{
    const Artifact& artifact = m_order.artifact;
    const auto from = base::Version::parse(m_order.from);
    const DeltaRef* delta = from ? artifact.deltaFrom(*from) : nullptr;
    const ReleaseAsset* asset = delta ? m_order.release.asset(delta->asset) : nullptr;

    if (!asset || delta->size >= artifact.size || !base::Fs::existsAny(m_order.fromPath))
    {
        return false;
    }

    m_deltaPath = m_order.path + ".udelta";

    DownloadRequest request;
    request.request = m_host.request(*asset);
    request.destPath = m_deltaPath;
    request.expectedSize = delta->size;
    request.expectedSha256 = delta->sha256;

    m_host.progress(
        0, "Downloading update (" + delta->asset + " instead of " + artifact.asset + ")",
        base::Json().set("delta", true).set("deltaBytes", double(delta->size)).set("fullBytes", double(artifact.size)));
    enqueue(request);
    return true;
}

void PackageFetch::finishDelta()
{
    m_host.progress(1, "Rebuilding the package from the delta", {});

    const std::string file = std::exchange(m_deltaPath, {});
    const auto result = pkg::Delta::apply(m_order.fromPath, file, m_order.path);

    base::Fs::remove(file);

    if (result && CachedFile::matches(m_order.path, m_order.artifact))
    {
        m_host.log("info", "package rebuilt from a delta");
        m_host.got();
        return;
    }

    m_host.log("warn", "delta could not be used (" + (result ? std::string("hash mismatch") : result.error().message) +
                           "); downloading the full package");
    base::Fs::remove(m_order.path);
    whole();
}

void PackageFetch::whole()
{
    const Artifact& artifact = m_order.artifact;
    DownloadRequest request;

    if (artifact.url.empty())
    {
        request.request = m_host.request(*m_order.release.asset(artifact.asset));
    }
    else
    {
        // pinned to the vendor: a plain request, never the update source's credentials, and no hop off the allowed
        // hosts
        request.request.url = artifact.url;
        request.request.setHeader("User-Agent", "updraft-agent");
        request.request.timeoutMs = 30000;
        request.allowedHosts = m_order.hosts;
    }

    request.destPath = m_order.path;
    request.expectedSize = artifact.size;
    request.expectedSha256 = artifact.sha256;
    m_host.progress(0, "Downloading " + m_name, {});
    enqueue(request);
}

void PackageFetch::stop()
{
    m_stopped = true;

    if (m_askingNearby)
    {
        m_nearby->cancel();
        return;
    }

    m_downloads.cancel(m_id);
}

bool PackageFetch::resume()
{
    if (m_askingNearby)
    {
        start(m_order); // what a machine nearby sent was not kept
        return true;
    }

    m_stopped = false;
    return m_downloads.resume(m_id);
}

void PackageFetch::onProgress(const DownloadProgress& download)
{
    if (download.id != m_id || m_stopped)
    {
        return;
    }

    const double fraction = download.total > 0 ? double(download.received) / double(download.total) : 0;
    base::Json extra;

    extra.set("bytes", double(download.received))
        .set("total", double(download.total))
        .set("rate", download.bytesPerSec);

    if (download.bytesPerSec > 0 && download.total > 0)
    {
        extra.set("eta", double(download.total - download.received) / download.bytesPerSec);
    }

    m_host.progress(fraction, "Downloading " + m_name, std::move(extra));
}

void PackageFetch::onFinished(int id)
{
    if (id != m_id || m_stopped)
    {
        return;
    }

    if (!m_deltaPath.empty())
    {
        finishDelta();
        return;
    }

    m_host.got();
}

void PackageFetch::onFailed(int id, const base::Error& error)
{
    if (id != m_id || m_stopped)
    {
        return;
    }

    if (m_deltaPath.empty())
    {
        m_host.failed(error.message);
        return;
    }

    // a delta is only an optimisation: any problem falls back to the whole package
    m_host.log("warn", "delta download failed (" + error.message + "); downloading the full package");
    base::Fs::remove(std::exchange(m_deltaPath, {}));
    whole();
}

std::string PackageFetch::nameOf(const std::string& url)
{
    const auto parsed = base::Url::parse(url);

    if (!parsed)
    {
        return url;
    }

    const std::string& path = parsed->path();

    return base::Url::percentDecode(path.substr(path.find_last_of('/') + 1));
}

} // namespace updraft::agent
