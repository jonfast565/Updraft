// +--------------------------------------------------------------------------------------------------+
// | File:        Catalogue.h                                                                         |
// | Description: The fleet's catalogue as this machine has it, kept in the state database.           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/TrustKeeper.h"
#include "updraft/base/Time.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/CatalogKeeper.h"
#include "updraft/model/Grant.h"
#include "updraft/model/GrantNumbers.h"
#include "updraft/state/StateDb.h"

#include <map>
#include <optional>
#include <set>
#include <string>

namespace updraft::agent
{

// The fleet's catalogue as this machine has it, kept in the state database. What counts is said by CatalogKeeper; here
// is where it is stored, and when its grants are looked at again. Nothing outside this class asks whether a grant
// counts.
class UPDRAFT_AGENT_EXPORT Catalogue
{
public:
    Catalogue(StateDb& db, const TrustKeeper& trust, TrustKeeper::Log log);
    bool load(std::string* err); // once the database is open; false: its records are damaged

    // Takes over a catalogue from the update source; "" or why it is ignored. The one before stays then.
    std::string take(const std::string& json, const std::string& sigFile, const std::string& etag, base::TimePoint now);
    std::string etag() const; // "" when the stored one does not count any more: it has to come again

    // The one that counts now, null without one. One that has expired is still there to look at, but lets nothing in.
    const Catalog* current() const { return m_keeper.current(); }

    const Catalog::Package* find(std::string_view package) const { return m_keeper.find(package); }

    std::int64_t serial() const;         // -1 without one
    std::set<std::string> icons() const; // the pictures its packages have, by SHA-256

    // What lets this package in, when somebody still does; else nothing, and *why.
    std::optional<Grant> grant(const std::string& package, base::TimePoint now, std::string* why = nullptr) const
    {
        return judged(now).grant(package, now, why);
    }

    bool withdrawn(const std::string& package, base::TimePoint now) const { return judged(now).withdrawn(package); }

    // The packages whose grant is for the operating system's package manager, by the name it has there.
    std::map<std::string, std::string> systemNames(std::string_view manager, base::TimePoint now) const
    {
        return judged(now).systemNames(manager, now);
    }

private:
    const CatalogKeeper& judged(base::TimePoint now) const; // again when the trust, the catalogue or the time changed
    bool save(std::string* why);

    StateDb& m_db;
    const TrustKeeper& m_trust;
    TrustKeeper::Log m_log;
    AcceptedSerials m_serials{ Right::kSoftware };
    GrantNumbers m_numbers;
    mutable CatalogKeeper m_keeper;
    mutable std::int64_t m_judgedTrust = -1;
    mutable std::optional<base::TimePoint> m_judgedAt;
    mutable std::chrono::minutes m_judgeAgain{ 0 }; // so long after it
};

} // namespace updraft::agent
