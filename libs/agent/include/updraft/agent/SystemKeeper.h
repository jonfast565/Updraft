#pragma once
// Keeps the operating system as the fleet's settings say (`system.*`). One pass looks at everything once; when to do that, and on which
// thread, is SystemRunner's.

#include "updraft/agent/Export.h"
#include "updraft/model/SystemItems.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace updraft::agent {

// How one kind of thing is read and changed on this machine.
class UPDRAFT_AGENT_EXPORT SystemPart {
public:
    struct Seen {
        SystemState state;                      // InPlace, Restart (in place once it has started again) or Differs; anything else: it can't or must not be changed
        base::Json now;                         // what is there, enough to put it back; null = nothing is there
        bool managed = false;                   // somebody else sets values of this kind on this machine, and there is one: unless it is ours, it is theirs
    };
    struct Done { bool ok = true; std::string why; };
    virtual ~SystemPart() = default;
    virtual Seen look(const SystemItem &item) = 0;                                     // changes nothing
    virtual Done keep(const SystemItem &, const base::Json &) { return {}; }           // puts away what `now` alone can't bring back
    virtual Done apply(const SystemItem &item, const base::Json &now) = 0;
    virtual Done restore(const SystemItem &item, const base::Json &before) = 0;
    virtual bool same(const base::Json &a, const base::Json &b) const { return a == b; }
    virtual void tidy(const std::vector<base::Json> &) {}                              // what was put away and is none of these can go
};

class UPDRAFT_AGENT_EXPORT SystemKeeper {
public:
    using Kind = SystemItem::Kind;
    using Parts = std::map<Kind, std::shared_ptr<SystemPart>>;
    using Cancelled = std::function<bool()>;
    static constexpr std::int64_t kRetry = 6 * 60 * 60;        // seconds; what failed may have cost a service a restart
    static constexpr const char *kFile = "/system.json";       // in the state folder

    struct Wish {
        SystemItems items;
        std::set<Kind> locked;                                 // the machine's owner decides these: what was done stays, and isn't kept
        bool onTrial = false;                                  // the settings are new, and the server hasn't been reached with them yet
    };
    struct Change { std::string id, what, why; };              // what: set, put-back, taken-back, given-back, undone, failed
    struct Outcome {
        std::map<std::string, SystemState> states;             // of all that is for this system, by SystemItem::id()
        std::vector<Change> changes;
    };

    // `system`: which one this is, as in SystemItems::systems(). `noPart`: why nothing can be done where a kind has no part.
    SystemKeeper(std::string file, Parts parts, std::string system, std::string noPart = "not-here", Cancelled cancelled = [] { return false; });
    Outcome pass(const Wish &wish, std::int64_t now);

    // The server was reached with the settings: there is no way back any more. False: that can't be written down.
    static bool confirm(const std::string &file);
    static std::set<Kind> locked(const std::vector<std::string> &locks);
    static std::string here();

private:
    SystemPart *part(Kind kind) const;
    bool save() const;
    void undoTrial();
    void takeBack(const std::string &id, const char *what);
    void takeBackDropped(const Wish &wish);
    void giveBack(const Wish &wish);
    void sameUnderOtherNames(const std::vector<const SystemItem *> &items);
    SystemState one(const SystemItem &item, const Wish &wish);
    SystemState change(const SystemItem &item, const SystemPart::Seen &seen, bool onTrial, bool again);
    static bool inPlace(const SystemState &s) { return s.is == SystemState::Is::InPlace || s.is == SystemState::Is::Restart; }

    std::string m_file;
    Parts m_parts;
    std::string m_system, m_noPart;
    Cancelled m_cancelled;
    SystemRecord m_record;
    Outcome m_out;
    std::int64_t m_now = 0;
};

} // namespace updraft::agent
