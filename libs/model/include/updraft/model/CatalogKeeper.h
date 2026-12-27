// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogKeeper.h                                                                     |
// | Description: The fleet's catalogue as one machine has it, for the agent and the clients for old  |
// |              systems: whether a newer one is taken over, and which of its packages somebody let  |
// |              in.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/model/AcceptedSerials.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/CheckedGrants.h"
#include "updraft/model/Export.h"
#include "updraft/model/Grant.h"
#include "updraft/model/GrantNumbers.h"
#include "updraft/model/Trust.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <string_view>

namespace updraft
{

// The fleet's catalogue as one machine has it, for the agent and the clients for old systems: whether a newer one is
// taken over, and which of its packages somebody let in. It reads and writes nothing: the records are the caller's, and
// count only once `save` kept them.
class UPDRAFT_MODEL_EXPORT CatalogKeeper
{
public:
    using Save = std::function<bool(std::string* why)>;

    struct Records
    {
        AcceptedSerials& serials;
        GrantNumbers& numbers;
        CheckedGrants* checked = nullptr; // null: every signature is looked at each time
    };

    // `machine`: what the trust file calls this one.
    CatalogKeeper(const Trust& trust, std::function<std::string()> machine, Records records, Save save)
        : m_trust(trust),
          m_machine(std::move(machine)),
          m_records(records),
          m_save(std::move(save))
    {}

    // The one that was stored here. False when it isn't the one accepted last: it is as good as none, and has to come
    // again.
    bool restore(std::string_view stored);
    // Takes over a newer one; "" or why it is ignored, and the one before stays then. Its grants count after judge().
    std::string take(std::string_view json, std::string_view sigFile, base::TimePoint now,
                     std::string* signer = nullptr);
    // Looks at all grants: a withdrawn one has to be seen to be remembered. Needed again when the trust, the catalogue
    // or the time changed.
    // "" or why what was seen could not be kept, and then no grant counts.
    std::string judge(base::TimePoint now);

    const Catalog* current() const; // null without one that counts. One that has expired is still there to look at
    const Catalog::Package* find(std::string_view package) const;
    // What lets this package in, when somebody still does; else nothing, and *why.
    std::optional<Grant> grant(std::string_view package, base::TimePoint now, std::string* why = nullptr) const;
    // Whether somebody took its grant back, or an older one than was seen here is offered. It outlives the catalogue's
    // own end.
    bool withdrawn(std::string_view package) const;
    // The packages whose grant is for the operating system's package manager, by the name it has there.
    std::map<std::string, std::string> systemNames(std::string_view manager, base::TimePoint now) const;

private:
    struct Judged
    {
        std::optional<Grant> grant;
        std::string why;
        bool withdrawn = false;
    };

    std::optional<Grant> checked(const Catalog::Package& p, base::TimePoint now, const std::set<std::string>& known,
                                 CheckedGrants* next, std::string* why) const;
    static bool saysWithdrawn(const Catalog::Package& p);
    bool keep(GrantNumbers numbers, CheckedGrants checked, std::string* why);

    const Trust& m_trust;
    std::function<std::string()> m_machine;
    Records m_records;
    Save m_save;
    std::optional<Catalog> m_catalog;
    std::string m_hash; // of the file it was read from
    std::map<std::string, Judged, std::less<>> m_judged;
};

} // namespace updraft
