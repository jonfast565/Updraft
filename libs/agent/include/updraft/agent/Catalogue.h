#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/base/Time.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Catalog.h"
#include "updraft/state/StateDb.h"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent {

// The fleet's catalogue as this machine has it: the newest signed one, kept in the state database, and which of its packages somebody let in.
// Nothing outside this class asks whether a grant counts.
class UPDRAFT_AGENT_EXPORT Catalogue {
public:
    Catalogue(StateDb &db, const TrustKeeper &trust, TrustKeeper::Log log);
    bool load(std::string *err);                      // once the database is open; false: its records are damaged

    // Takes over a catalogue from the update source; "" or why it is ignored. The one before stays then.
    std::string take(const std::string &json, const std::string &sigFile, const std::string &etag, base::TimePoint now);
    std::string etag() const;                         // "" when the stored one does not count any more: it has to come again

    // The one that counts now, null without one. One that has expired is still there to look at, but lets nothing in.
    const Catalog *current() const;
    const Catalog::Package *find(std::string_view package) const;
    std::int64_t serial() const;                      // -1 without one
    std::set<std::string> icons() const;              // the pictures its packages have, by SHA-256

    // What lets this package in, when somebody still does; else nothing, and *why.
    std::optional<Grant> grant(const std::string &package, base::TimePoint now, std::string *why = nullptr) const;
    // The packages whose grant is for the operating system's package manager, by the name it has there.
    std::map<std::string, std::string> systemNames(std::string_view manager, base::TimePoint now) const;

private:
    struct Judged {
        std::optional<Grant> grant;
        std::string why;
    };
    void judge(base::TimePoint now) const;            // all of them again, when the trust, the catalogue or the time changed

    StateDb &m_db;
    const TrustKeeper &m_trust;
    TrustKeeper::Log m_log;
    std::optional<Catalog> m_catalog;
    AcceptedSerials m_serials{Right::kSoftware};
    mutable GrantNumbers m_numbers;
    mutable std::map<std::string, Judged, std::less<>> m_judged;
    mutable std::int64_t m_judgedTrust = -1, m_judgedSerial = -1;
    mutable base::TimePoint m_judgedAt{};
};

} // namespace updraft::agent
