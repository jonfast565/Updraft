// +--------------------------------------------------------------------------------------------------+
// | File:        SystemKeeper.h                                                                      |
// | Description: Keeps the operating system's settings as the fleet set them, and undoes or gives    |
// |              back what is no longer wanted.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Export.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemItems.h"
#include "updraft/model/SystemPart.h"
#include "updraft/model/SystemRecord.h"
#include "updraft/model/SystemState.h"

#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <vector>

// Keeps the operating system as the fleet's settings say (`system.*`). One pass looks at everything once; when to do
// that is its caller's. The agent and the clients for old systems use it; each has its own parts.

namespace updraft
{

class UPDRAFT_MODEL_EXPORT SystemKeeper
{
public:
    using Kind = SystemItem::Kind;
    using Parts = std::map<Kind, std::shared_ptr<SystemPart>>;
    using Cancelled = std::function<bool()>;
    static constexpr std::int64_t kRetry = 6 * 60 * 60; // seconds; what failed may have cost a service a restart

    struct Wish
    {
        SystemItems items;
        std::set<Kind> locked; // the machine's owner decides these: what was done stays, and isn't kept
        bool onTrial = false;  // the settings are new, and the server hasn't been reached with them yet
    };

    struct Change
    {
        std::string id;
        std::string what;
        std::string why;
    }; // what: set, put-back, taken-back, given-back, undone, failed

    struct Outcome
    {
        std::map<std::string, SystemState> states; // of all that is for this system, by SystemItem::id()
        std::vector<Change> changes;
    };

    // Where SystemRecord is written down. read: "" when there is none, nullopt when it can't be read. write: false when
    // it isn't on the disk.
    struct Store
    {
        std::function<std::optional<std::string>()> read;
        std::function<bool(const std::string&)> write;
    };

    // `system`: which one this is, as in SystemItems::systems(). `noPart`: why nothing can be done where a kind has no
    // part.
    SystemKeeper(
        Store store, Parts parts, std::string system, std::string noPart = "not-here",
        Cancelled cancelled =
            []
        {
            return false;
        });
    Outcome pass(const Wish& wish, std::int64_t now);

    // The server was reached with the settings: there is no way back any more. False: that can't be written down.
    static bool confirm(const Store& store);
    static std::set<Kind> locked(const std::vector<std::string>& locks);

private:
    SystemPart* part(Kind kind) const;
    bool load();
    bool save() const;
    void undoTrial();
    void undoTrialOf(const std::string& id, const SystemRecord::Entry& entry);
    void takeBack(const std::string& id, const char* what);
    void takeBackDropped(const Wish& wish);
    void forgetLocked(const Wish& wish, const std::vector<const SystemItem*>& items);
    void giveBack(const Wish& wish);
    void sameUnderOtherNames(const std::vector<const SystemItem*>& items);
    // `item` goes on with the record of the same thing under a name that none of `items` has any more.
    void takeOtherName(const SystemItem& item, const std::vector<const SystemItem*>& items);
    SystemState one(const SystemItem& item, const Wish& wish);
    SystemState change(const SystemItem& item, const SystemPart::Seen& seen, bool onTrial, bool again);

    static bool inPlace(const SystemState& s)
    {
        return s.is == SystemState::Is::InPlace || s.is == SystemState::Is::Restart;
    }

    Store m_store;
    Parts m_parts;
    std::string m_system;
    std::string m_noPart;
    Cancelled m_cancelled;
    SystemRecord m_record;
    Outcome m_out;
    std::int64_t m_now = 0;
};

} // namespace updraft
