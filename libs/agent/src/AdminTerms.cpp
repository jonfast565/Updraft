#include "updraft/agent/AdminTerms.h"

#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;
using base::Time;
using Is = AccountReport::Is;
using Op = fleet::AccountChange::Op;
using State = AdminTerm::State;

namespace
{

std::vector<std::string> administrators(const AccountReport& r)
{
    std::vector<std::string> out;

    for (const auto& a : r.accounts)
    {
        if (a.admin == Is::Yes)
        {
            out.push_back(a.name);
        }
    }

    return out;
}

bool has(const std::vector<std::string>& all, const std::string& one)
{
    return std::find(all.begin(), all.end(), one) != all.end();
}

Json namesOf(const std::vector<std::string>& all)
{
    Json out
    {
        Json::Array{}
    };

    for (const std::string& n : all)
    {
        out.push(n);
    }

    return out;
}

} // namespace

AdminTerms::AdminTerms(io::Scheduler& scheduler, Host host, const std::string& saved)
    : m_host(std::move(host)),
      m_mark(m_host.boot()),
      m_timer(scheduler)
{
    m_timer.setCallback(
        [this]
        {
            tick();
        });
    read(saved);

    // One that was being given when the agent stopped: nobody was told that it worked, so it goes back.
    for (Term& t : m_terms)
    {
        if (t.phase == Phase::Giving)
        {
            t.phase = Phase::Given;
            t.end = "interrupted";
        }
    }

    if (any())
    {
        m_timer.start(std::chrono::seconds(1));
    }
}

// ---- what there is ---------------------------------------------------------------------------------------------------

AdminTerms::Term* AdminTerms::open(const std::string& account)
{
    const auto t = std::find_if(m_terms.begin(), m_terms.end(),
                                [&](const Term& one)
                                {
                                    return one.phase != Phase::Over && one.shown.account == account;
                                });
    return t == m_terms.end() ? nullptr : &*t;
}

AdminTerms::Term* AdminTerms::byId(const std::string& id)
{
    const auto t = std::find_if(m_terms.begin(), m_terms.end(),
                                [&](const Term& one)
                                {
                                    return one.shown.id == id;
                                });
    return t == m_terms.end() ? nullptr : &*t;
}

bool AdminTerms::any() const
{
    return std::any_of(m_terms.begin(), m_terms.end(),
                       [](const Term& t)
                       {
                           return t.phase != Phase::Over;
                       });
}

const AdminTerm* AdminTerms::of(const std::string& account) const
{
    const Term* t = const_cast<AdminTerms*>(this)->open(account);
    return t && t->phase == Phase::Given ? &t->shown : nullptr;
}

std::vector<AdminTerm> AdminTerms::all() const
{
    std::vector<AdminTerm> out;

    for (const Term& t : m_terms)
    {
        if (t.phase != Phase::Giving)
        {
            out.push_back(t.shown);
        }
    }

    return out;
}

std::chrono::seconds AdminTerms::left(const AdminTerm& shown) const
{
    const Term* t = const_cast<AdminTerms*>(this)->byId(shown.id);

    if (!t || t->phase == Phase::Over || !t->end.empty())
    {
        return std::chrono::seconds(0);
    }

    const BootMark now = m_host.boot();
    const std::int64_t used =
        t->usedMs +
        (BootMark::another(m_mark, now) ? now.uptimeMs : std::max<std::int64_t>(0, now.uptimeMs - m_mark.uptimeMs));
    const auto byUse = std::chrono::milliseconds(shown.minutes * 60000 - used);
    const auto byClock = std::chrono::duration_cast<std::chrono::milliseconds>(
        Time::parseIso(shown.until).value_or(m_host.now()) - m_host.now());
    return std::max(std::chrono::seconds(0), std::chrono::ceil<std::chrono::seconds>(std::min(byUse, byClock)));
}

// ---- giving ----------------------------------------------------------------------------------------------------------

std::string AdminTerms::give(const Wanted& w, const std::string& command, Done done)
{
    const std::string id = base::Crypto::toHex(base::Crypto::randomBytes(12));
    AccountKeeper::Job job;
    job.id = command;
    job.before = [this, w, id](const AccountReport& now)
    {
        return begin(w, id, now);
    };

    job.work = [name = w.account](AccountSystem& system)
    {
        return AccountSystem::carryOut(system, { Op::Admin, name, 0 });
    };

    job.done = [this, id, done = std::move(done)](const Outcome& o, const AccountReport&)
    {
        given(id, o);

        if (done)
        {
            done(o);
        }
    };

    return m_host.accounts().add(std::move(job));
}

// Written down before anything is given. Whoever has the rights already keeps them: nothing here may end what it did not begin.
std::optional<AdminTerms::Outcome> AdminTerms::begin(const Wanted& w, const std::string& id, const AccountReport& now)
{
    const fleet::AccountChange change{ Op::Admin, w.account, 0 };
    if (const std::string why = change.refusal(now); !why.empty())
    {
        return Outcome
        {
            why == "failed" ? "failed" : "refused",
            why
        };
    }

    count();
    const auto since = m_host.now();
    Term* running = open(w.account);

    if (running && !running->end.empty())
    {
        return Outcome
        {
            "refused",
            "rights-ending"
        };
    }

    const Is is = now.find(w.account)->admin;
    if (!running && is != Is::No)
    {
        return is == Is::Yes ? Outcome{ "applied", "unchanged" } : Outcome{ "refused", "admin-unknown" };
    }

    if (!running && now.find(w.account)->enabled == Is::No)
    {
        return Outcome
        {
            "refused",
            "account-locked"
        };
    }

    Term t;

    t.shown =
    {
        id,
        w.account,
        Time::toIso(since),
        Time::toIso(since + std::chrono::minutes(w.minutes)),
        w.minutes,
        w.how,
        AdminTerm::line(w.by),
        AdminTerm::line(w.why),
        State::Running,
        {},
        {},
        {},
        {}
    };

    if (running)
    { // the rights are there: only their end moves
        t.before = running->before;
        t.alone = running->alone;
        t.phase = Phase::Given;
        *running = t;
    }
    else
    {
        t.before = administrators(now);
        t.alone = std::none_of(now.accounts.begin(), now.accounts.end(),
                               [](const auto& a)
                               {
                                   return a.admin == Is::Yes && a.enabled == Is::Yes;
                               });
        m_terms.push_back(t);
    }

    keep();
    m_timer.start(kLook);

    if (!running)
    {
        return std::nullopt;
    }

    m_host.record("warn", sentence(t));
    m_host.changed();

    return Outcome
    {
        "applied",
        {}
    };
}

void AdminTerms::given(const std::string& id, const Outcome& o)
{
    Term* t = byId(id);

    if (!t || t->phase != Phase::Giving)
    {
        return;
    }

    t->phase = Phase::Given;

    if (o.outcome == "applied")
    {
        m_host.record("warn", sentence(*t));
    }
    else
    {
        t->end = "interrupted"; // a tool that failed half-way may have done it all the same
    }

    keep();
    m_host.changed();

    if (!t->end.empty())
    {
        takeBack(*t);
    }
}

std::string AdminTerms::sentence(const Term& t) const
{
    const AdminTerm& s = t.shown;
    return s.account + " is an administrator for " + fleet::AccountChange::howLong(int(s.minutes)) +
           (s.how == "ahead" ? ", as allowed beforehand"
            : s.by.empty()   ? ""
                             : ", allowed by " + s.by) +
           (s.why.empty() ? "" : ": " + s.why);
}

// ---- the end ---------------------------------------------------------------------------------------------------------

bool AdminTerms::endNow(const std::string& account)
{
    Term* t = open(account);

    if (!t || t->phase != Phase::Given)
    {
        return false;
    }

    if (t->end.empty())
    {
        t->end = "early";
    }

    keep();
    takeBack(*t);
    return true;
}

std::string AdminTerms::change(const std::string& command, const fleet::AccountChange& c)
{
    AccountKeeper::Job job;
    job.id = command;
    job.work = [c](AccountSystem& system)
    {
        return AccountSystem::carryOut(system, c);
    };

    job.done = [this, c](const Outcome& o, const AccountReport&)
    {
        if (o.outcome != "applied")
        {
            return;
        }

        if (c.op == Op::Admin)
        {
            for (Term& t : m_terms)
            {
                if (t.phase != Phase::Over && !has(t.before, c.name))
                {
                    t.before.push_back(c.name); // that one is meant to stay
                }
            }
        }

        Term* t = open(c.name);
        if (t && (c.op == Op::Admin || c.op == Op::NoAdmin))
        {
            close(*t, c.op == Op::Admin ? "for-good" : "command");
        }
        else
        {
            keep();
        }
    };

    return m_host.accounts().add(std::move(job));
}

void AdminTerms::takeBack(Term& t)
{
    if (t.working)
    {
        return;
    }

    t.working = true;
    AccountKeeper::Job job;
    job.work = [name = t.shown.account, alone = t.alone](AccountSystem& system)
    {
        return AccountSystem::endTerm(system, name, alone);
    };

    job.done = [this, id = t.shown.id](const Outcome& o, const AccountReport& after)
    {
        takenBack(id, o, after);
    };

    m_host.accounts().add(std::move(job));
}

void AdminTerms::takenBack(const std::string& id, const Outcome& o, const AccountReport& after)
{
    Term* t = byId(id);

    if (!t || t->phase == Phase::Over)
    {
        return;
    }

    t->working = false;

    if (o.outcome == "applied")
    {
        for (const std::string& n : administrators(after))
        {
            if (!has(t->before, n) && !open(n) && t->shown.added.size() < AdminTerm::kMostAdded)
            {
                t->shown.added.push_back(n);
            }
        }

        return close(*t, o.code == "no-account" ? "account-gone" : t->end);
    }

    const auto wait = ++t->tries < 10 ? kAgain : kLater;
    t->again = m_host.now() + wait;
    t->againUp = m_host.boot().uptimeMs + std::chrono::milliseconds(wait).count();
    const bool news = t->shown.state != State::Kept || t->shown.trouble != o.code;
    t->shown.state = State::Kept;
    t->shown.trouble = o.code;
    keep();

    if (!news)
    {
        return;
    }

    m_host.record("error", "the administrator rights of " + t->shown.account + " could not be taken back (" + o.code +
                               "); it is tried again");
    m_host.changed();
}

void AdminTerms::close(Term& t, const std::string& end)
{
    t.phase = Phase::Over;
    t.shown.state = State::Ended;
    t.shown.ended = Time::toIso(m_host.now());
    t.shown.end = end;
    t.shown.trouble.clear();
    std::string more;

    for (const std::string& n : t.shown.added)
    {
        more += (more.empty() ? "; new administrators since then: " : ", ") + n;
    }

    m_host.record(more.empty() ? "info" : "warn", end == "for-good"
                                                      ? t.shown.account + " is an administrator for good now"
                                                      : t.shown.account + " is no administrator any more" + more);

    while (std::count_if(m_terms.begin(), m_terms.end(),
                         [](const Term& o)
                         {
                             return o.phase == Phase::Over;
                         }) > std::ptrdiff_t(kRemembered))
    {
        m_terms.erase(std::find_if(m_terms.begin(), m_terms.end(),
                                   [](const Term& o)
                                   {
                                       return o.phase == Phase::Over;
                                   }));
    }

    keep();

    if (!any())
    {
        m_timer.stop();
    }

    m_host.changed();
}

// Both the clock and the machine's own running count, whichever is through first: turning the clock back gains nothing.
void AdminTerms::count()
{
    const BootMark now = m_host.boot();
    const std::int64_t gone =
        BootMark::another(m_mark, now) ? now.uptimeMs : std::max<std::int64_t>(0, now.uptimeMs - m_mark.uptimeMs);
    m_mark = now;

    for (Term& t : m_terms)
    {
        if (t.phase != Phase::Over)
        {
            t.usedMs += gone;
        }
    }
}

void AdminTerms::tick()
{
    count();
    const auto now = m_host.now();
    std::vector<std::string> over;

    for (Term& t : m_terms)
    {
        if (t.phase != Phase::Given)
        {
            continue;
        }

        if (t.end.empty() &&
            (t.usedMs >= t.shown.minutes * 60000 || now >= Time::parseIso(t.shown.until).value_or(now)))
        {
            t.end = "time";
        }

        const bool waits = t.tries > 0 && now < t.again && m_mark.uptimeMs < t.againUp;
        if (!t.end.empty() && !waits)
        {
            over.push_back(t.shown.id);
        }
    }

    if (!over.empty() || now - m_kept >= std::chrono::minutes(1) || now < m_kept)
    {
        keep();
    }

    for (const std::string& id : over)
    {
        if (Term* t = byId(id))
        {
            takeBack(*t);
        }
    }

    if (any())
    {
        m_timer.start(kLook);
    }
}

// ---- kept ------------------------------------------------------------------------------------------------------------

void AdminTerms::read(const std::string& saved)
{
    const auto all = Json::parse(saved);

    if (!all || !(*all)["terms"].isArray())
    {
        return;
    }

    const BootMark then{ (*all)["boot"].asString(), (*all)["uptime_ms"].asInt() };

    for (const Json& j : (*all)["terms"].array())
    {
        auto shown = AdminTerm::read(j["term"]);

        if (!shown)
        {
            continue;
        }

        Term t;
        t.shown = std::move(*shown);
        t.phase = j["phase"].asString() == "giving" ? Phase::Giving
                  : t.shown.state == State::Ended   ? Phase::Over
                                                    : Phase::Given;
        t.usedMs = j["used_ms"].asInt();
        t.alone = j["alone"].asBool();
        t.end = j["end"].asString();

        for (const Json& n : j["before"].array())
        {
            t.before.push_back(n.asString());
        }

        m_terms.push_back(std::move(t));
    }

    m_mark = then; // what went by while no agent ran counts, too
    count();
}

void AdminTerms::keep()
{
    m_kept = m_host.now();

    if (m_terms.empty())
    {
        return m_host.save({});
    }

    Json all
    {
        Json::Array{}
    };

    for (const Term& t : m_terms)
    {
        all.push(Json()
                     .set("term", t.shown.toJson())
                     .set("phase", t.phase == Phase::Giving ? "giving" : "given")
                     .set("used_ms", t.usedMs)
                     .set("alone", t.alone)
                     .set("end", t.end)
                     .set("before", namesOf(t.before)));
    }

    m_host.save(Json().set("boot", m_mark.id).set("uptime_ms", m_mark.uptimeMs).set("terms", std::move(all)).dump());
}

} // namespace updraft::agent
