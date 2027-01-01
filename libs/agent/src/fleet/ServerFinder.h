// +--------------------------------------------------------------------------------------------------+
// | File:        ServerFinder.h                                                                      |
// | Description: Finds this machine's fleet server again after it has got another address            |
// |              (docs/finding-servers.md).                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NetworkWatch.h"
#include "updraft/agent/Voice.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/ThreadHandle.h"
#include "updraft/discover/FoundPlace.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/io/ScopedScheduler.h"
#include "updraft/io/Timer.h"

#include <chrono>
#include <functional>
#include <memory>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace updraft::agent
{

class TrustKeeper;

// Finds this machine's fleet server again after it has got another address (docs/finding-servers.md). While the server
// answers nothing happens. Once it has been silent for a while, everybody nearby is asked, and an answer counts only
// with the signature of one of the fleet's servers. Everything for the server then goes to where it was found
// (io::Detours); the settings stay as they are. It is remembered once the server has answered there, and checked anew
// at each start and with each trust file.
class ServerFinder
{
public:
    static constexpr const char* kFile = "/server-found.json"; // in the state folder
    static constexpr std::chrono::minutes kSilence{ 10 };      // before it looks, and between two searches

    struct Around
    {
        const AgentConfig& config;
        TrustKeeper& trust;
        Voice& voice;
        io::Scheduler& scheduler;
        discover::Seeker::Ask seek;
        std::function<void()> tryNow; // there is another address to try
    };

    explicit ServerFinder(Around around);
    ~ServerFinder();
    ServerFinder(const ServerFinder&) = delete;
    ServerFinder& operator=(const ServerFinder&) = delete;

    void load();            // once it is known whom this machine trusts
    void heard(bool there); // the server answered, or nobody did
    void networkChanged();
    void trustChanged(); // whether the server that was found is still one of the fleet's

private:
    using Clock = std::chrono::steady_clock;

    bool on() const { return m_around.config.report.find && !m_origin.empty(); }

    void lookIn(std::chrono::milliseconds delay);
    void look();
    void found(const std::vector<discover::Answer>& answers);
    void go(const discover::FoundPlace& place); // or back to the address in the settings, for an empty one
    std::optional<discover::Place> placeOf(const discover::FoundPlace& place) const;
    std::chrono::milliseconds silence(); // not the same for all machines: they would all ask at once

    Around m_around;
    std::string m_origin;        // the server in the settings, which something else may stand in for
    discover::FoundPlace m_kept; // has worked, and is on the disk
    discover::FoundPlace m_now;  // where everything goes now; empty: to the address in the settings
    bool m_heard = false;        // since the start
    bool m_silent = false;       // nobody has answered since the last answer
    bool m_looking = false;
    std::mt19937 m_random
    {
        std::random_device{}()
    };
    io::ScopedScheduler m_scheduler;
    io::Timer m_timer;
    std::unique_ptr<NetworkWatch> m_watch; // once it runs
    base::ThreadHandle m_thread;           // one search; it posts what it found
};

} // namespace updraft::agent
