// +--------------------------------------------------------------------------------------------------+
// | File:        NearbyServer.h                                                                      |
// | Description: Gives this machine's cached Updraft packages to others at the site: GET             |
// |              /package/<sha256>, nothing else, and only to machines of the same fleet             |
// |              (NearbyPass).                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/NearbyConfig.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/model/TrustFile.h"

#include <atomic>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace updraft::http
{

class HttpServer;
class Responder;
struct Request;

}

namespace updraft::agent
{

// Gives this machine's cached Updraft packages to others at the site: GET /package/<sha256>, nothing else, and only to
// machines of the same fleet (NearbyPass). There is no list. Vendor installers are never offered. A package pruned from
// the cache is gone from here too.
class UPDRAFT_AGENT_EXPORT NearbyServer
{
public:
    using Log = std::function<void(const std::string& level, const std::string& message)>;
    static constexpr int kMaxTransfers = 8; // more at once are told 503 and download elsewhere
    static constexpr int kRetrySec = 60;    // the address may appear later (a cable, Wi-Fi)

    NearbyServer(io::Scheduler& scheduler, NearbyConfig config, Log log);
    ~NearbyServer();
    NearbyServer(const NearbyServer&) = delete;
    NearbyServer& operator=(const NearbyServer&) = delete;

    // Listens, and offers the packages `cached` names once each was hashed (on a thread of its own).
    void start(std::vector<std::string> cached);
    // A package that was just checked against the signed manifest. Any thread.
    void offer(const std::string& sha256, const std::string& path);
    void believe(const TrustFile& fleet); // whose machines may ask; until then none may. Any thread.
    std::uint16_t port() const;           // 0 while it does not listen

    int transfers() const { return m_transfers->load(); }

private:
    static bool isSha256(std::string_view s);

    void listen();
    void handle(const std::shared_ptr<http::Responder>& r, const http::Request& q);
    std::string refusal(const http::Request& q) const; // "" = a machine of this fleet asks
    std::string fileFor(const std::string& sha256) const;

    NearbyConfig m_config;
    Log m_log;
    std::unique_ptr<http::HttpServer> m_http;
    io::Timer m_retry;
    bool m_told = false; // the reason it cannot listen was logged
    mutable std::mutex m_mutex;
    std::map<std::string, std::string> m_offers; // sha256 -> file
    std::shared_ptr<const TrustFile> m_fleet;
    std::shared_ptr<std::atomic<int>> m_transfers = std::make_shared<std::atomic<int>>(0);
    std::atomic<bool> m_stop{ false };
    std::thread m_scan;
};

} // namespace updraft::agent
