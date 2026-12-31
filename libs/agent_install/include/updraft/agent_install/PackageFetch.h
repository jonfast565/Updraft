// +--------------------------------------------------------------------------------------------------+
// | File:        PackageFetch.h                                                                      |
// | Description: Gets the package of one job, in the cheapest way there is: from a machine nearby,   |
// |              else as a delta to the package of the installed version, else whole from the update |
// |              source or the vendor.                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/agent_install/NearbyFetch.h"
#include "updraft/base/Error.h"
#include "updraft/base/Json.h"
#include "updraft/github/Release.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"
#include "updraft/model/Artifact.h"
#include "updraft/state/StateDb.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadProgress.h"
#include "updraft/transfer/DownloadRequest.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// Gets the package of one job, in the cheapest way there is: from a machine nearby, else as a delta to the package of
// the installed version, else whole from the update source or the vendor. Whatever way it came, its size and SHA-256
// are those of the signed manifest. Scheduler thread only.
class UPDRAFT_AGENT_INSTALL_EXPORT PackageFetch
{
public:
    struct Order
    {
        Artifact artifact;
        Release release;                // where the artifact and its deltas are
        std::vector<std::string> hosts; // a vendor's download may come from these
        std::string path;               // where the checked package goes
        std::string from;               // the installed version, when a delta may start there
        std::string fromPath;           // and its package
    };

    struct Host
    {
        std::function<io::HttpRequest(const ReleaseAsset&)> request;
        std::function<io::HttpRequest(const std::string& url)> requestUrl; // the source's, for a redirect
        std::function<void(double fraction, const std::string& detail, base::Json extra)> progress;
        std::function<void(const std::string& level, const std::string& message)> log;
        std::function<void()> got; // the checked package is at Order::path
        std::function<void(const std::string& why)> failed;
    };

    PackageFetch(io::HttpClient& http, io::Scheduler& scheduler, StateDb& db, std::int64_t maxBytesPerSec, Host host);

    void askNearby(std::vector<std::string> peers, NearbyFetch::Pass pass); // from now on, the machines nearby first
    void start(Order order);
    void fetch(const DownloadRequest& request, const std::string& name); // one file as it is, whole
    void stop();   // no event follows; the part that is here is kept
    bool resume(); // after stop()

private:
    void fromSource();
    void whole();
    bool delta();
    void finishDelta();
    void enqueue(const DownloadRequest& request);
    void onProgress(const DownloadProgress& download);
    void onFinished(int id);
    void onFailed(int id, const base::Error& error);
    NearbyFetch::Events nearbyEvents();
    static std::string nameOf(const std::string& url); // the last part of its path, decoded

    io::HttpClient& m_http;
    io::Scheduler& m_scheduler;
    Host m_host;
    DownloadManager m_downloads;
    std::unique_ptr<NearbyFetch> m_nearby; // while the owner names machines nearby
    Order m_order;
    std::string m_name;      // of what is fetched, for people
    std::string m_deltaPath; // set while a delta (not the whole package) is being downloaded
    int m_id = 0;            // the running or stopped download
    bool m_askingNearby = false;
    bool m_stopped = true;
};

} // namespace updraft::agent
