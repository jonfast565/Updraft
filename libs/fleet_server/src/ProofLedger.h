// +--------------------------------------------------------------------------------------------------+
// | File:        ProofLedger.h                                                                       |
// | Description: Which requests of one machine were seen.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <cstdint>
#include <string>
#include <vector>

// Which requests of one machine were seen. A counter counts once; requests under way together may arrive in any order.
// Each start of the agent has a run of its own, and one follows the other. So when an earlier run speaks again, there
// are two copies of this machine.
//
// Old clients (OldClients.h) run for a moment only, and are never two at a time. Each answer offers them the run of
// their next request instead. One that goes on from an earlier place was restored from a backup, or is a copy: it is a
// copy once the other one goes on too.
class ProofLedger
{
public:
    enum class Verdict
    {
        Fresh,
        Seen,
        Behind,
        Copied
    };
    static constexpr std::size_t kTogether = 32;
    static constexpr std::size_t kRuns = 16;

    Verdict take(const std::string& run, std::int64_t counter); // only what is Fresh or Copied changes anything
    void offer(const std::string& run);                         // with the answer to the last request that was Fresh

    std::int64_t next() const { return m_most + 1; } // what a machine whose clock went back goes on with

    updraft::base::Json toJson() const;
    static ProofLedger fromJson(const updraft::base::Json& o); // what this wrote; anything else is a new one

private:
    std::string m_run;
    std::int64_t m_since = 0;
    std::int64_t m_most = 0;
    std::vector<std::int64_t> m_recent; // the newest, rising
    std::vector<std::string> m_earlier; // for old clients: what the ones left behind would go on with
    std::string m_offered;
    bool m_offers = false;

    Verdict follow(const std::string& run, std::int64_t counter);
    void leave(const std::string& run);
};
