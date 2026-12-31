// +--------------------------------------------------------------------------------------------------+
// | File:        PendingRelease.h                                                                    |
// | Description: A downloaded, verified release that is held (the "pending.<product>" setting): what |
// |              it is, since when and why it waits.                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/state/StateDb.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::agent
{

// A downloaded, verified release that is held (the "pending.<product>" setting): what it is, since when and why it
// waits. Members: version, from, since, mode, reason, notes, released, external, installAt, approved, when, forceAt,
// launchedAt. The record is kept whole, so members a newer agent added survive. Times are written as local times with
// no offset, as the agent always wrote them: the agent's windows show them as they are.
class UPDRAFT_AGENT_INSTALL_EXPORT PendingRelease
{
public:
    PendingRelease() = default;
    static PendingRelease parse(std::string_view stored); // empty unless it is a JSON object
    static PendingRelease load(const StateDb& db, const std::string& product);
    static bool save(StateDb& db, const std::string& product, const PendingRelease& p); // empty clears it

    bool empty() const { return m_o.size() == 0; }

    const base::Json& json() const { return m_o; }

    std::string stored() const { return empty() ? std::string() : m_o.dump(); }

    bool has(std::string_view key) const { return m_o.contains(key); }

    std::string text(std::string_view key) const { return m_o[key].asString(); }

    bool flag(std::string_view key) const { return m_o[key].asBool(); }

    std::optional<base::TimePoint> time(std::string_view key) const;

    const base::Json& member(std::string_view key) const { return m_o[key]; }

    PendingRelease& set(std::string_view key, base::Json v);
    PendingRelease& setTime(std::string_view key, base::TimePoint t);
    PendingRelease& erase(std::string_view key);

    std::string version() const { return text("version"); }

    std::string reason() const { return text("reason"); }

private:
    base::Json m_o = base::Json::Object{};
};

} // namespace updraft::agent
