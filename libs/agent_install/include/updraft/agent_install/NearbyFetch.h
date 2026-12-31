// +--------------------------------------------------------------------------------------------------+
// | File:        NearbyFetch.h                                                                       |
// | Description: Asks the owner's nearby machines for one package before the update source is used.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/io/Timer.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadProgress.h"

#include <cstdint>
#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

// Asks the owner's nearby machines for one package before the update source is used. The size and hash come from the
// signed manifest, so a peer can only waste time, and not much: one attempt each, five seconds of silence or a crawl
// ends it. It is told with this machine's certificate which fleet asks (NearbyPass). No proxy, no redirects, and a
// .part file of its own, so what a peer sent is never continued from the real source. Scheduler thread only.
class UPDRAFT_AGENT_INSTALL_EXPORT NearbyFetch
{
public:
    struct Limits
    {
        int silenceMs = 5000;
        int paceMs = 10000;                        // looked at this often...
        std::int64_t minBytesPerPace = 320 * 1024; // ...it must have sent this much more
    };

    struct Package
    {
        std::string sha256;
        std::int64_t size = 0;
        std::string dest; // where the checked package goes
    };

    struct Events
    {
        std::function<void(const DownloadProgress&)> progress;
        std::function<void(const std::string& peer)> done;  // the checked package is at `dest`
        std::function<void(const std::string& why)> gaveUp; // no peer had it; nothing is left behind
    };

    // The Authorization header of a request for this path; "" = this machine can't show whose it is, and nobody is
    // asked.
    using Pass = std::function<std::string(const std::string& path)>;

    NearbyFetch(io::HttpClient& http, io::Scheduler& scheduler, std::vector<std::string> peers, Pass pass,
                Events events);
    void setLimits(const Limits& l);

    void start(Package package);
    void cancel(); // no event follows; what was fetched is deleted

    bool active() const { return m_id != 0; }

private:
    void askNext();
    void onFinished();
    void onFailed(const std::string& why);
    void checkPace();
    void clean() const;

    std::string partial() const { return m_package.dest + ".nearby"; }

    DownloadManager m_downloads;
    std::vector<std::string> m_peers;
    Pass m_pass;
    Events m_events;
    Limits m_limits;
    io::Timer m_pace;
    Package m_package;
    std::size_t m_next = 0; // the peer to ask after this one
    int m_id = 0;           // the running download, 0 = none
    std::int64_t m_received = 0;
    std::int64_t m_atLastLook = 0;
    std::string m_why; // what each peer answered
};

} // namespace updraft::agent
