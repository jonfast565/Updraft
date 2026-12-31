// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyDesk.h                                                                        |
// | Description: Looks at the update source: the trust file, the catalogue and the policy, in this   |
// |              order.                                                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/github/FetchedFile.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Policy.h"

#include <chrono>
#include <functional>
#include <map>
#include <optional>
#include <string>

namespace updraft
{

class GitHubClient;
class StateDb;

} // namespace updraft

namespace updraft::agent
{

struct AgentConfig;
class Catalogue;
class HomeUpdates;
class PolicyHost;
class TrustKeeper;

// Looks at the update source: the trust file, the catalogue and the policy, in this order. A policy counts once its
// signature, its form and its number were checked; one that fails never replaces the last good one. What an accepted
// policy means for this machine is the host's.
class UPDRAFT_AGENT_EXPORT PolicyDesk
{
public:
    // What it works with; all of it belongs to the agent.
    struct Around
    {
        AgentConfig& config;
        StateDb& db;
        TrustKeeper& trust;
        Catalogue& catalogue;
        ReleaseSource& source;
        HomeUpdates& home;
        GitHubClient& client;
    };

    PolicyDesk(const Around& around, PolicyHost& host);

    bool restore(); // the numbers of the policies accepted so far; false when that record is damaged
    void check();   // one round; the host hears how it goes

    void lookAgain() { m_again = true; } // once the round under way is over

    void fetchTrust(std::function<void()> then); // only the trust file, then goes on, whatever came of it
    std::optional<Policy> stored() const;
    bool fleetHasUpdates() const; // the update source is the fleet's own server

    bool checking() const { return m_checking; }

    std::chrono::steady_clock::time_point began() const { return m_began; } // the last round

    std::optional<base::TimePoint> last() const { return m_last; } // when a round ended

    const std::string& problem() const { return m_problem; } // of the last round, "" = none

    bool nothingYet() const { return m_nothingYet; } // the last round found a fleet that has published nothing so far

    auto newestBy() const { return m_serials.newestBy(); }

private:
    // Asks for the files without the token, and goes on without it when everybody may have them.
    void lookWithoutToken(std::function<void(bool open)> then);
    void takeTrust(const FetchedFile& file, const std::string& sig, std::function<void()> then);
    void fetchCatalogue(std::function<void()> then);
    void fetchPolicy();
    void onPolicyFetched(base::Result<FetchedFile> doc);
    void acceptPolicy(const std::string& bytes, const std::string& sig, const std::string& etag);
    void storeAndApply(const Policy& policy, const std::string& bytes, const std::string& etag,
                       const std::string& signer);
    void useStoredPolicy();
    void finishCheck();
    void failCheck(const std::string& level, const std::string& message);
    bool awaitsFirstPolicy(const base::Error& e) const;

    AgentConfig& m_config;
    StateDb& m_db;
    TrustKeeper& m_trust;
    Catalogue& m_catalogue;
    ReleaseSource& m_source;
    HomeUpdates& m_home;
    GitHubClient& m_client;
    PolicyHost& m_host;
    AcceptedSerials m_serials;
    bool m_checking = false;
    bool m_again = false; // something was published while a round was under way
    bool m_nothingYet = false;
    std::chrono::steady_clock::time_point m_began{};
    std::optional<base::TimePoint> m_last;
    std::string m_problem;
};

} // namespace updraft::agent
