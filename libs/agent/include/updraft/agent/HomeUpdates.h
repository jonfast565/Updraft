// +--------------------------------------------------------------------------------------------------+
// | File:        HomeUpdates.h                                                                       |
// | Description: What is special about an agent that belongs to no fleet and goes by Updraft's own   |
// |              (HomeFleet): it needs a token only while the repository is private, finds out by    |
// |              itself when it no longer is, and keeps nothing once it joins a fleet.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Error.h"
#include "updraft/base/Time.h"
#include "updraft/github/GitHubClient.h"
#include "updraft/io/HttpClient.h"
#include "updraft/state/StateDb.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::agent
{

// What is special about an agent that belongs to no fleet and goes by Updraft's own (HomeFleet): it needs a token only
// while the repository is private, finds out by itself when it no longer is, and keeps nothing once it joins a fleet.
class UPDRAFT_AGENT_EXPORT HomeUpdates
{
public:
    static constexpr std::chrono::hours kLookEvery{ 24 };

    HomeUpdates(const AgentConfig& config, StateDb& db, io::HttpClient& http);

    static bool serves(const AgentConfig& config);

    // At the start, before anything of the state is read. False: what was kept could not be forgotten.
    bool settle();

    // Whether it is time to ask without the token; `refused`: GitHub just didn't take it.
    bool wantsLook(base::TimePoint now, bool refused) const;
    // `open`: the files are there for everybody.
    void look(base::TimePoint now, std::function<void(bool open)> then);
    // The token goes out of agent.json: "" or why not.
    std::string dropToken() const;

    static bool refusedToken(const base::Error& e);
    // What to say instead of "not found", which GitHub answers for a private repository, too.
    std::string said(const base::Error& e) const;

private:
    static GitHubConfig withoutToken(GitHubConfig config);

    bool forget();

    const AgentConfig& m_config;
    StateDb& m_db;
    std::unique_ptr<GitHubClient> m_open; // without the token
};

} // namespace updraft::agent
