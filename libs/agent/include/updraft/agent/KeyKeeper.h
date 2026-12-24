#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/base/Version.h"
#include "updraft/model/TrustedKeys.h"
#include "updraft/state/StateDb.h"

#include <functional>
#include <string>

namespace updraft::agent {

// The one place in the agent that says which keys count: the configured ones, and those that followed them (keys.json, model/KeyChain.h).
// What was learned is in the state database; the owner's agent.json is never written.
class UPDRAFT_AGENT_EXPORT KeyKeeper {
public:
    using Log = std::function<void(const std::string &level, const std::string &message)>;
    KeyKeeper(StateDb &db, const AgentConfig &config, Log log);
    void load();                                 // once the database is open; until then the configured keys count

    const TrustedKeys &keys() const { return m_keys; }
    fleet::CommandKeys commandKeys() const;      // command_keys as they stand today; empty when the owner lists none
    // For the tray app, which knows nothing of keys that follow one another, to check one command again: {"public_key"}, the one that
    // signed it, or {"operators"}, one key for each person.
    base::Json trustFor(const fleet::SignedBy &by) const;
    std::string machineHash() const;             // does not change with the key

    // Takes over a keys.json, from wherever it came. Nothing changes unless it could be saved; false when it has to come again.
    bool take(const std::string &json);
    std::string etag() const;                    // of the last one the update source sent
    void setEtag(const std::string &etag);
    std::string seen() const;                    // SHA-256 of the last one looked at: nobody needs to send it again

    // Whether to ask the update source for the file now. One that had none is asked once a day, or when a signature fails (`urgent`).
    bool due(base::TimePoint now, bool urgent) const;
    void absent(base::TimePoint now);

    // Why the updater's own package may not go to `version`: that version may know only the configured key. "" = it may.
    std::string downgradeRefusal(const base::Version &version) const;
    void ranAs(const std::string &selfVersion);  // this program follows keys; it is this version of the updater's package

    base::Json report() const;                   // fingerprints only: {"sequence","publisher","commands"[,"problem"]}

private:
    static base::Json fingerprints(const std::vector<std::string> &keys);
    StateDb &m_db;
    const AgentConfig &m_config;
    Log m_log;
    TrustedKeys m_keys;
    std::string m_problem;                       // of the last file: refused, and why in one word
};

} // namespace updraft::agent
