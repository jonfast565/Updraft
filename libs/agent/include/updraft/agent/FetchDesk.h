// +--------------------------------------------------------------------------------------------------+
// | File:        FetchDesk.h                                                                         |
// | Description: The files the fleet had this machine fetch: one downloads, the others wait behind   |
// |              it.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/FetchQueue.h"
#include "updraft/agent/FileFetcher.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/Scheduler.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

namespace updraft
{

class StateDb;

}

namespace updraft::agent
{

// The files the fleet had this machine fetch: one downloads, the others wait behind it. Both are kept in the state
// database, so that a restart goes on with them. For the scheduler's thread only.
class UPDRAFT_AGENT_EXPORT FetchDesk
{
public:
    struct Host
    {
        std::function<void(const std::string& command, const ScriptChunk&)> chunk;
        std::function<void(const std::string& command)> started; // one that had waited
        std::function<void(const std::string& command, const FileFetcher::Result&)> ended;
        std::function<void(const std::string& text)> record; // always kept
        std::function<void(const std::string& text)> log;
    };

    FetchDesk(const AgentConfig& config, StateDb& db, io::HttpClient& http, io::Scheduler& scheduler, Host host);

    std::string refusal(const fleet::Fetch& fetch) const; // downloads-off, host, size or busy; "" = it may start
    void start(const std::string& command, const fleet::Fetch& fetch); // or behind the one that is running
    void resume();                                                     // after the agent started
    void next();                                                       // the first that isn't held, if none is running

    const std::string& running() const { return m_command; } // the command; "" = none

    bool paused() const { return m_fetcher && m_fetcher->paused(); }

    bool pause() { return m_fetcher->pause(); }

    void goOn() { m_fetcher->resume(); }

    void cancel() { m_fetcher->cancel(); }

    bool waits(const std::string& command) const { return m_waiting.holds(command); }

    bool held(const std::string& command) const { return m_waiting.held(command); }

    void hold(const std::string& command, bool held) { m_waiting.hold(command, held); }

    void drop(const std::string& command); // one that waits

private:
    void wait(const std::string& command, const fleet::Fetch& fetch);
    void run(const std::string& command, const fleet::Fetch& fetch, std::int64_t lastSeq);
    void remember(const std::string& command, const fleet::Fetch& fetch, std::int64_t seq);
    void ended(const std::string& command, const FileFetcher::Result& result);
    void save();
    static FileFetcher::Result refused(const std::string& why);

    const AgentConfig& m_config;
    StateDb& m_db;
    io::HttpClient& m_http;
    io::Scheduler& m_scheduler;
    Host m_host;
    std::string m_command; // what m_fetcher downloads for
    std::unique_ptr<FileFetcher> m_fetcher;
    FetchQueue m_waiting;
};

} // namespace updraft::agent
