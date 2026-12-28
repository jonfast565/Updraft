#include "updraft/model/SystemKeeper.h"

#include "updraft/model/SystemPart.h"

#include "updraft/model/SettingsSchema.h"

#include <algorithm>

namespace updraft
{

using base::Json;
using Is = SystemState::Is;
using Entry = SystemRecord::Entry;

SystemKeeper::SystemKeeper(Store store, Parts parts, std::string system, std::string noPart, Cancelled cancelled)
    : m_store(std::move(store)),
      m_parts(std::move(parts)),
      m_system(std::move(system)),
      m_noPart(std::move(noPart)),
      m_cancelled(std::move(cancelled))
{}

std::set<SystemKeeper::Kind> SystemKeeper::locked(const std::vector<std::string>& locks)
{
    static const std::map<Kind, const char*> paths
    {
        {
            Kind::Firewall,
            "system.firewall"
        },
        {
            Kind::ScreenLock,
            "system.screen_lock"
        },
        {
            Kind::Updates,
            "system.updates"
        },
        {
            Kind::Service,
            "system.services"
        },
        {
            Kind::File,
            "system.files"
        },
        {
            Kind::Registry,
            "system.registry"
        },
        {
            Kind::Preference,
            "system.preferences"
        }
    };

    std::set<Kind> all;

    for (const auto& [kind, path] : paths)
    {
        if (SettingsSchema::locked(path, locks))
        {
            all.insert(kind);
        }
    }

    return all;
}

SystemPart* SystemKeeper::part(Kind kind) const
{
    const auto it = m_parts.find(kind);

    return it == m_parts.end() ? nullptr : it->second.get();
}

// Without knowing what was there before nothing is changed, and nothing that was put away is thrown away.
bool SystemKeeper::load()
{
    const auto text = m_store.read();

    if (!text || SystemRecord::damaged(*text))
    {
        return false;
    }

    m_record = SystemRecord::parse(*text);
    return true;
}

bool SystemKeeper::save() const
{
    return (m_record.all().empty() && m_store.read().value_or("?").empty()) || m_store.write(m_record.dump());
}

bool SystemKeeper::confirm(const Store& store)
{
    const auto text = store.read();

    if (!text)
    {
        return false;
    }

    if (SystemRecord::damaged(*text))
    {
        return true; // nothing could be put back with it, and other settings must not wait for that
    }

    SystemRecord record = SystemRecord::parse(*text);
    bool any = false;

    for (const auto& [id, e] : std::map(record.all()))
    {
        if (e.trial.isNull())
        {
            continue;
        }

        record.find(id)->trial = Json();
        any = true;
    }

    return !any || store.write(record.dump());
}

SystemKeeper::Outcome SystemKeeper::pass(const Wish& wish, std::int64_t now)
{
    m_out = {};
    m_now = now;

    const bool known = load();

    if (known && !wish.onTrial)
    {
        undoTrial(); // whatever is wished for now: the settings that wanted it are gone
    }

    if (wish.items.apply == SystemItems::Apply::Off)
    {
        return m_out;
    }

    std::vector<const SystemItem*> here;

    for (const SystemItem& i : wish.items.items)
    {
        if (i.system.empty() || i.system == m_system)
        {
            here.push_back(&i);
        }
    }

    if (!known)
    {
        for (const SystemItem* i : here)
        {
            m_out.states[i->id()] = { Is::Unknown, "record-damaged" };
        }

        return m_out;
    }

    if (wish.items.apply == SystemItems::Apply::Keep)
    {
        sameUnderOtherNames(here);
        forgetLocked(wish, here);
        takeBackDropped(wish);

        if (!wish.onTrial)
        {
            giveBack(wish); // it makes a machine looser, and nothing would tighten it again if the settings failed
        }
    }

    for (const SystemItem* i : here)
    {
        if (m_cancelled())
        {
            break;
        }

        m_out.states[i->id()] = one(*i, wish);
    }

    if (m_cancelled())
    {
        return m_out;
    }

    std::vector<Json> kept;

    for (const auto& [id, e] : m_record.all())
    {
        for (const Json& j : { e.before, e.trial["there"] })
        {
            kept.push_back(j);
        }
    }

    for (const auto& [kind, p] : m_parts)
    {
        p->tidy(kept);
    }

    return m_out;
}

// The settings on trial failed. What they changed goes back to what was there just before, if it is still as they left
// it.
void SystemKeeper::undoTrial()
{
    for (const auto& [id, entry] : std::map(m_record.all()))
    {
        if (entry.trial.isNull())
        {
            continue;
        }

        if (m_cancelled())
        {
            return;
        }

        undoTrialOf(id, entry);
    }
}

void SystemKeeper::undoTrialOf(const std::string& id, const Entry& entry)
{
    const auto item = SystemItem::of(id, entry.wanted, m_system);
    SystemPart* systemPart = item ? part(item->kind) : nullptr;

    if (item && !systemPart)
    {
        return; // later: this agent can't now
    }

    const auto seen = systemPart ? systemPart->look(*item) : SystemPart::Seen{};

    if (systemPart && seen.state.is == Is::Unknown)
    {
        return;
    }

    if (systemPart && (entry.ours.isNull() ? inPlace(seen.state) : systemPart->same(seen.now, entry.ours)))
    {
        const auto done = systemPart->restore(*item, entry.trial["there"]);

        m_out.changes.push_back({ id, done.ok ? "undone" : "failed", done.why });

        if (!done.ok)
        {
            return;
        }
    }

    Entry* recorded = m_record.find(id);
    if (entry.trial["fresh"].asBool())
    {
        m_record.forget(id);
    }
    else
    {
        recorded->wanted = entry.trial["wanted"];
        recorded->ours = entry.trial["ours"];
        recorded->set = entry.trial["set"].asBool();
        recorded->trial = Json();
    }

    save();
}

// The value from before, if ours is still there. Somebody else's is left alone.
void SystemKeeper::takeBack(const std::string& id, const char* what)
{
    Entry* entry = m_record.find(id);

    if (!entry)
    {
        return;
    }

    const auto item = SystemItem::of(id, entry->wanted, m_system);
    SystemPart* systemPart = item ? part(item->kind) : nullptr;

    if (item && !systemPart)
    {
        return; // not now: this agent can't, or not any more
    }

    const auto seen = systemPart ? systemPart->look(*item) : SystemPart::Seen{};

    if (systemPart && seen.state.is == Is::Unknown)
    {
        return;
    }

    if (systemPart && (entry->ours.isNull() ? inPlace(seen.state) : systemPart->same(seen.now, entry->ours)))
    {
        const auto done = systemPart->restore(*item, entry->before);

        if (done.ok || entry->state.why != done.why)
        {
            m_out.changes.push_back({ id, done.ok ? what : "failed", done.why });
        }

        entry->state = { Is::Failed, done.why };

        if (!done.ok)
        {
            save();
            return;
        }
    }

    m_record.forget(id);
    save();
}

void SystemKeeper::takeBackDropped(const Wish& wish)
{
    std::map<std::string, const SystemItem*> wanted;

    for (const SystemItem& i : wish.items.items)
    {
        if (i.system.empty() || i.system == m_system)
        {
            wanted[i.id()] = &i;
        }
    }

    for (const auto& [id, e] : std::map(m_record.all()))
    {
        const auto was = SystemItem::of(id, e.wanted, m_system);

        // What the server's signature is enough for stays: dropping it must not make a machine looser.
        if (was && (was->readyMade() || wish.locked.contains(was->kind)))
        {
            continue;
        }

        const auto it = wanted.find(id);
        if (was && it != wanted.end() && it->second->about() == was->about())
        {
            continue;
        }

        if (m_cancelled())
        {
            return;
        }

        takeBack(id, "taken-back");
    }
}

// The owner decides now what this name stands for. What the fleet did under it stays, and has no name any more to be
// taken back by.
void SystemKeeper::forgetLocked(const Wish& wish, const std::vector<const SystemItem*>& items)
{
    for (const SystemItem* i : items)
    {
        const Entry* entry = m_record.find(i->id());
        const auto was =
            entry && wish.locked.contains(i->kind) ? SystemItem::of(i->id(), entry->wanted, m_system) : std::nullopt;
        if (!was || was->about() == i->about())
        {
            continue;
        }

        m_record.forget(i->id());
        save();
    }
}

void SystemKeeper::giveBack(const Wish& wish)
{
    for (const std::string& id : wish.items.giveBack)
    {
        const auto hasId = [&](const SystemItem& i)
        {
            return i.id() == id;
        };

        const bool wanted = std::any_of(wish.items.items.begin(), wish.items.items.end(), hasId);
        const auto item = SystemItem::of(id, Json(), m_system);
        if (!wanted && item && !wish.locked.contains(item->kind))
        {
            takeBack(id, "given-back");
        }
    }
}

void SystemKeeper::sameUnderOtherNames(const std::vector<const SystemItem*>& items)
{
    for (const SystemItem* item : items)
    {
        if (!m_record.find(item->id()))
        {
            takeOtherName(*item, items);
        }
    }
}

void SystemKeeper::takeOtherName(const SystemItem& item, const std::vector<const SystemItem*>& items)
{
    for (const auto& [id, entry] : m_record.all())
    {
        const auto was = SystemItem::of(id, entry.wanted, m_system);
        if (!was || was->about() != item.about())
        {
            continue;
        }

        const auto hasId = [&id = id](const SystemItem* one)
        {
            return one->id() == id;
        };

        if (std::any_of(items.begin(), items.end(), hasId))
        {
            continue;
        }

        m_record.rename(std::string(id), item.id());
        return;
    }
}

SystemState SystemKeeper::one(const SystemItem& item, const Wish& wish)
{
    SystemPart* systemPart = part(item.kind);

    if (!systemPart)
    {
        return { Is::Impossible, m_noPart };
    }

    const auto seen = systemPart->look(item);
    const std::string id = item.id();
    Entry* entry = m_record.find(id);

    // It had another one's name until now, and that one couldn't be given back yet: what was there before must not get
    // mixed up.
    const auto was = entry ? SystemItem::of(id, entry->wanted, m_system) : std::nullopt;
    if (was && !was->readyMade() && was->about() != item.about())
    {
        return
        {
            inPlace(seen.state) || wish.items.apply == SystemItems::Apply::Watch
                ? seen.state
                : SystemState{ Is::Failed, "other-first" }
        };
    }

    const bool same = entry && entry->wanted == item.wanted();

    if (inPlace(seen.state))
    {
        if (entry && (!same || !entry->set))
        {
            // it was changed and nobody wrote down that it worked, or somebody else did it
            entry->wanted = item.wanted();
            entry->ours = seen.now;
            entry->set = true;
            entry->state = seen.state;
            save();
        }

        return seen.state;
    }

    if (seen.state.is == Is::Differs && seen.managed &&
        !(entry && !entry->ours.isNull() && systemPart->same(seen.now, entry->ours)))
    {
        return { Is::Elsewhere, "managed" };
    }

    if (seen.state.is != Is::Differs || wish.items.apply != SystemItems::Apply::Keep)
    {
        return seen.state;
    }

    if (same && entry->state.is == Is::Failed && m_now >= entry->tried && m_now - entry->tried < kRetry)
    {
        return entry->state;
    }

    const bool again = same && entry->set;

    if (again && !m_record.mayPutBack(id, m_now))
    {
        if (entry->state.is != Is::ChangedBack)
        {
            m_out.changes.push_back({ id, "failed", "changed-back" });
        }

        entry->state = { Is::ChangedBack, "" };
        save();
        return entry->state;
    }

    return change(item, seen, wish.onTrial, again);
}

SystemState SystemKeeper::change(const SystemItem& item, const SystemPart::Seen& seen, bool onTrial, bool again)
{
    const std::string id = item.id();
    SystemPart* systemPart = part(item.kind);

    const auto failed = [&](const std::string& why)
    {
        m_out.changes.push_back({ id, "failed", why });
        return SystemState{ Is::Failed, why };
    };

    if (const auto kept = systemPart->keep(item, seen.now); !kept.ok)
    {
        return failed(kept.why);
    }

    const Entry* was = m_record.find(id);
    Json back = was ? Json().set("fresh", false).set("wanted", was->wanted).set("ours", was->ours).set("set", was->set)
                    : Json().set("fresh", true);

    if (was && !was->trial.isNull())
    {
        back = was->trial; // what was there before the first of them
    }
    else
    {
        back.set("there", seen.now);
    }

    const SystemRecord before = m_record;
    Entry& entry = m_record.begin(item, seen.now, m_now);

    if (onTrial)
    {
        entry.trial = std::move(back);
    }

    if (!save())
    {
        // without the value from before nothing is changed
        m_record = before;
        return failed("not-written-down");
    }

    const auto done = systemPart->apply(item, seen.now);
    const auto after = systemPart->look(item);

    entry.ours = after.now;
    entry.set = done.ok && inPlace(after.state);

    entry.state = entry.set ? after.state
                            : SystemState
                            {
                                Is::Failed, !done.why.empty()          ? done.why
                                            : !after.state.why.empty() ? after.state.why
                                                                       : "did-not-stay"
                            };

    if (entry.set)
    {
        m_out.changes.push_back({ id, again ? "put-back" : "set", "" });
    }
    else
    {
        failed(entry.state.why);
    }

    const SystemState now = entry.state;

    save();
    return now;
}

} // namespace updraft
