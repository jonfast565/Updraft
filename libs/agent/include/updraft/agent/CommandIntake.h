#pragma once
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/KeyKeeper.h"
#include "updraft/agent/Export.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/state/StateDb.h"

#include <deque>
#include <optional>
#include <string>
#include <utility>

namespace updraft::agent {

// The door signed commands come in by: checks each envelope against the owner's keys (command_keys, or the publisher
// key when there are none) and the serials already used, records the serial of one it lets in, and says once which
// refusals the operators should hear about. The serials live in the state database.
class UPDRAFT_AGENT_EXPORT CommandIntake {
public:
    static constexpr std::size_t kMaxRefusals = 32;

    CommandIntake(StateDb &db, const AgentConfig &config, const KeyKeeper &keys) : m_db(db), m_config(config), m_keys(keys) {}

    // False when a serial in the database cannot be read: nothing may come in, or an old command could run again.
    bool readable() const;
    // The command, when it may run now: its serial is recorded first, so a crash in the middle can never replay it.
    fleet::VerifiedCommand take(const std::string &envelope, base::TimePoint now);
    // The report of a refusal, once per envelope; nullopt when there is nothing (more) to say. Reporting makes the
    // server answer, and it may answer with the same command, so this is what keeps the two from going round for ever.
    std::optional<base::Json> refusal(const fleet::VerifiedCommand &v, const std::string &envelope, base::TimePoint now);
    // What the next report tells the server so it sends only commands that could run: the serials used, and the
    // envelopes refused since the agent started.
    void describe(base::Json::Object &fields) const;

private:
    fleet::VerifiedCommand verify(const std::string &envelope, const fleet::CommandContext &ctx) const;
    bool remember(const std::string &envelope, base::TimePoint now);
    std::optional<std::int64_t> serial(const char *setting) const;

    StateDb &m_db;
    const AgentConfig &m_config;
    const KeyKeeper &m_keys;
    std::deque<std::pair<std::string, base::TimePoint>> m_refused;   // SHA-256 of the envelope, when
};

} // namespace updraft::agent
