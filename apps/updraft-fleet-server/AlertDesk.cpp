#include "AlertDesk.h"

#include "MachineAbout.h"
#include "updraft/base/LocalTime.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/AuditRecord.h"
#include "updraft/fleet/MachineTags.h"

#include <algorithm>

using updraft::base::Text;
using updraft::base::Time;
using updraft::fleet::Finding;
using updraft::fleet::Verdict;
using updraft::http::HttpServer;

AlertDesk::AlertDesk(updraft::db::Database& db, const MachineStore& machines, AuditLog& audit, Around around)
    : m_store(db),
      m_machines(machines),
      m_audit(audit),
      m_around(std::move(around)),
      m_sender(std::make_unique<AlertSender>(m_around.sender))
{}

bool AlertDesk::open(TimePoint now)
{
    if (!m_store.createTables())
    {
        return false;
    }

    m_settings = m_store.settings();
    m_live = m_store.onLine();
    m_start = now;
    return true;
}

void AlertDesk::heard(const std::string& machine, TimePoint now)
{
    m_heard[machine] = now;
    m_asked.insert(machine);
}

// ---- judging --------------------------------------------------------------------------------------------------------

void AlertDesk::tick(TimePoint now)
{
    takeResults(now);
    m_news = false;
    m_contacts = m_machines.contacts();
    m_open.clear();

    for (Alert& a : m_store.open())
    {
        const Key k{ a.rule, a.machine };
        m_open.emplace(k, std::move(a));
    }

    judgeContact(now);
    judgeRules(now);
    judgeEvents(now);
    raiseDue(now);

    if (now - m_dropped > std::chrono::hours(1))
    {
        m_store.drop(now);
        m_dropped = now;
    }

    if (m_news)
    {
        m_around.changed();
    }

    for (int i = 0; i < 2; ++i)
    {
        tell(i, now);
    }
}

void AlertDesk::end(const Alert& a, bool tell, TimePoint now)
{
    m_store.end(a.id, tell, now);
    m_news = m_news || !a.raised.empty();
}

void AlertDesk::endAll(const std::function<bool(const Alert&)>& which, TimePoint now)
{
    std::erase_if(m_open,
                  [&](const auto& entry)
                  {
                      if (!which(entry.second))
                      {
                          return false;
                      }

                      end(entry.second, false, now);
                      return true;
                  });
}

AlertDesk::TimePoint AlertDesk::lastHeard(const MachineStore::Contact& c) const
{
    TimePoint last = Time::parseIso(c.lastSeen).value_or(TimePoint{});

    for (const auto* known : { &m_heard, &m_lines })
    {
        if (const auto it = known->find(c.id); it != known->end())
        {
            last = std::max(last, it->second);
        }
    }

    return last;
}

int AlertDesk::silentMinutes(const MachineStore::Contact& c) const
{
    const int chosen = m_settings.contact.minutes;
    return m_live.contains(c.id)
               ? chosen
               : std::max(chosen, kMissedChecks * (c.intervalMinutes > 0 ? c.intervalMinutes : kUnknownInterval));
}

// A server that was off heard of nobody: its machines get the whole time again. An open alert ends only when the machine is back.
void AlertDesk::judgeContact(TimePoint now)
{
    for (const auto& c : m_contacts)
    {
        const bool line = m_around.onLine(c.id);

        if (line)
        {
            m_lines[c.id] = now;
        }

        const auto stood = m_lines.find(c.id);
        // it reports, but its line did not come back: it is asked by its checks from now on
        const auto told = m_heard.find(c.id);
        const bool without =
            !line && told != m_heard.end() &&
            told->second - (stood == m_lines.end() ? m_start : stood->second) > std::chrono::minutes(15);

        if (line && m_live.insert(c.id).second)
        {
            m_store.setOnLine(c.id, true);
        }

        if (without && m_live.erase(c.id))
        {
            m_store.setOnLine(c.id, false);
        }
    }

    std::map<std::string, const MachineStore::Contact*> watched;

    if (m_settings.contact.on)
    {
        for (const auto& c : m_contacts)
        {
            if (m_settings.contact.tag.empty() || c.tags.contains(m_settings.contact.tag))
            {
                watched[c.id] = &c;
            }
        }
    }

    endAll(
        [&](const Alert& a)
        {
            return a.rule.empty() && !watched.contains(a.machine);
        },
        now);

    for (const auto& [id, c] : watched)
    {
        const TimePoint last = lastHeard(*c);
        const auto open = m_open.find({ "", id });
        if (open != m_open.end())
        {
            if (last <= Time::parseIso(open->second.since).value_or(now))
            {
                continue;
            }

            end(open->second, true, now);
            m_open.erase(open);
        }
        else if (now - std::max(last, m_start) >= std::chrono::minutes(silentMinutes(*c)))
        {
            Alert a;
            a.machine = id;
            a.since = Time::toIso(last +
                                  std::chrono::milliseconds(999)); // whole seconds in the text: not before it was heard
            a.raised = Time::toIso(now);
            m_news = m_store.add(a) || m_news;
        }
    }
}

int AlertDesk::waitFor(const std::string& rule) const
{
    const auto it = std::find_if(m_settings.rules.begin(), m_settings.rules.end(),
                                 [&](const AlertSettings::Rule& r)
                                 {
                                     return r.rule == rule;
                                 });
    return it == m_settings.rules.end() ? -1 : it->minutes;
}

// Only of machines that reported since the last look, but for the first look and after somebody changed what is asked.
void AlertDesk::judgeRules(TimePoint now)
{
    const auto rules = titles();
    std::set<std::string> known;

    for (const auto& c : m_contacts)
    {
        known.insert(c.id);
    }

    endAll(
        [&](const Alert& a)
        {
            return !a.rule.empty() && eventTitle(a.rule).empty() &&
                   (waitFor(a.rule) < 0 || !rules.contains(a.rule) || !known.contains(a.machine));
        },
        now);

    constexpr std::size_t kOneByOne = 50;
    const bool all = m_all || m_asked.size() > kOneByOne;
    if (!m_settings.rules.empty())
    {
        if (all)
        {
            for (const auto& [machine, findings] : m_machines.findings({}, now))
            {
                for (const Finding& f : findings)
                {
                    takeFinding(machine, f, now);
                }
            }
        }
        else
        {
            for (const std::string& one : m_asked)
            {
                for (const auto& [machine, findings] : m_machines.findings(one, now))
                {
                    for (const Finding& f : findings)
                    {
                        takeFinding(machine, f, now);
                    }
                }
            }
        }
    }

    m_all = false;
    m_asked.clear();
}

// ---- events ---------------------------------------------------------------------------------------------------------

std::string AlertDesk::eventTitle(const std::string& rule)
{
    static const std::map<std::string, std::string> kinds
    {
        {
            "help",
            "Asks for help"
        },
        {
            "rights",
            "Administrator for a time"
        },
        {
            "kept",
            "Rights not taken back"
        },
        {
            "added",
            "New administrators"
        },
        {
            "trust",
            "Doesn't take the trust file"
        }
    };

    const auto colon = rule.find(':');
    const auto it = colon == std::string::npos ? kinds.end() : kinds.find(rule.substr(0, colon));
    return it == kinds.end() ? std::string() : it->second;
}

bool AlertDesk::wanted(const std::string& kind) const
{
    return kind == "help" ? m_settings.help : kind == "trust" ? m_settings.trust : m_settings.rights;
}

void AlertDesk::judgeEvents(TimePoint now)
{
    std::map<Key, Event> there;

    if (m_around.events)
    {
        for (Event& e : m_around.events())
        {
            if (wanted(e.key.substr(0, e.key.find(':'))))
            {
                const Key k{ e.key, e.machine };
                there.emplace(k, std::move(e));
            }
        }
    }

    endAll(
        [&](const Alert& a)
        {
            return !eventTitle(a.rule).empty() && !there.contains({ a.rule, a.machine });
        },
        now);

    for (const auto& [key, e] : there)
    {
        if (m_open.contains(key))
        {
            continue;
        }

        Alert a;
        a.rule = e.key;
        a.machine = e.machine;
        a.since = e.since;
        a.raised = Time::toIso(now);
        a.evidence = updraft::fleet::AuditEntry::clean(e.evidence, 200);
        m_news = m_store.add(a) || m_news;
    }
}

void AlertDesk::takeFinding(const std::string& machine, const Finding& f, TimePoint now)
{
    if (waitFor(f.ruleId) < 0)
    {
        return;
    }

    const auto open = m_open.find({ f.ruleId, machine });
    const bool fails = f.verdict == Verdict::Fail;

    if (open == m_open.end())
    {
        Alert a;
        a.rule = f.ruleId;
        a.machine = machine;
        a.since = Time::toIso(now);
        a.evidence = updraft::fleet::AuditEntry::clean(f.evidence, 200);

        if (fails)
        {
            m_store.add(a);
        }

        return;
    }

    if (fails || f.verdict == Verdict::Unknown)
    {
        open->second.failing = fails;
        return m_store.judged(open->second.id, fails,
                              fails ? updraft::fleet::AuditEntry::clean(f.evidence, 200) : open->second.evidence);
    }

    end(open->second, f.verdict == Verdict::Pass, now); // else a person decided it
    m_open.erase(open);
}

void AlertDesk::raiseDue(TimePoint now)
{
    for (const Alert& a : m_store.open())
    {
        if (!a.raised.empty() || !a.failing || a.rule.empty())
        {
            continue;
        }

        if (now - Time::parseIso(a.since).value_or(now) < std::chrono::minutes(waitFor(a.rule)))
        {
            continue;
        }

        m_store.raise(a.id, now);
        m_news = true;
    }
}

// ---- telling --------------------------------------------------------------------------------------------------------

void AlertDesk::takeResults(TimePoint now)
{
    std::vector<Result> results;

    {
        std::lock_guard lock(m_resultLock);
        results.swap(m_results);
    }

    for (const Result& done : results)
    {
        Receiver& r = m_receivers[done.receiver];
        const bool news = done.why.empty() != r.trouble.empty();
        r.busy = false;
        r.trouble = done.why;
        r.failures = done.why.empty() ? 0 : r.failures + 1;

        if (done.why.empty())
        {
            m_store.told(r.name, r.sent);
        }

        r.next =
            now + (done.why.empty() ? kBetween : std::chrono::minutes(std::min(60, 1 << std::min(6, r.failures - 1))));

        if (r.failures == 1)
        {
            m_audit.changed("alerts-not-sent", r.name,
                            Json().set("reason", updraft::fleet::AuditEntry::clean(done.why, 200)), now);
        }

        if (news)
        {
            m_around.changed();
        }
    }
}

std::set<std::string> AlertDesk::silenced(TimePoint now) const
{
    std::set<std::string> out;

    const auto all = m_store.silences(now);
    for (const auto& c : m_contacts)
    {
        if (std::any_of(all.begin(), all.end(),
                        [&](const AlertStore::Silence& s)
                        {
                            return s.tag.empty() ? s.machine == c.id : c.tags.contains(s.tag);
                        }))
        {
            out.insert(c.id);
        }
    }

    return out;
}

void AlertDesk::tell(int which, TimePoint now)
{
    Receiver& r = m_receivers[which];

    const bool on = which == 0 ? m_settings.mail.on : m_settings.webhook.on;
    if (!on && !r.busy)
    {
        return m_store.pass(r.name);
    }

    if (r.busy || now < r.next)
    {
        return;
    }

    std::vector<Alert> news = m_store.untold(r.name), quiet;
    const auto hushed = silenced(now);
    std::erase_if(news,
                  [&](const Alert& a)
                  {
                      if (!hushed.contains(a.machine))
                      {
                          return false;
                      }

                      if (!a.ended.empty())
                      {
                          quiet.push_back(a); // over before anybody was told: nobody will be
                      }

                      return true;
                  });

    if (!quiet.empty())
    {
        m_store.told(r.name, quiet);
    }

    if (news.empty() || m_settings.quietAt(updraft::base::LocalTime::fromUtc(now).minuteOfDay()))
    {
        return;
    }

    const auto open = m_store.open();
    const AlertMessage message(lines(news), std::size_t(std::count_if(open.begin(), open.end(),
                                                                      [](const Alert& a)
                                                                      {
                                                                          return !a.raised.empty();
                                                                      })));
    AlertSender::Job job;
    job.to = m_settings;
    job.webhook = which == 1;

    if (job.webhook)
    {
        job.body = message.body(now);
    }
    else
    {
        job.mail = message.mail(m_settings, now);
    }

    job.done = [this, which](const std::string& why)
    {
        std::lock_guard lock(m_resultLock);
        m_results.push_back({ which, why });
    };

    if (!m_sender->send(std::move(job)))
    {
        return; // next time
    }

    r.busy = true;
    r.sent = std::move(news);
}

std::map<std::string, std::string> AlertDesk::titles() const
{
    std::map<std::string, std::string> out;

    const Json rules = m_machines.rules();
    for (const Json& r : rules["rules"].array())
    {
        out[r["id"].asString()] = r["title"].asString().empty() ? r["id"].asString() : r["title"].asString();
    }

    return out;
}

std::vector<AlertMessage::Line> AlertDesk::lines(const std::vector<Alert>& alerts) const
{
    const auto rules = titles();
    std::map<std::string, std::string> names;

    for (const auto& c : m_contacts)
    {
        names[c.id] = c.name;
    }

    std::vector<AlertMessage::Line> out;

    for (const Alert& a : alerts)
    {
        const auto name = names.find(a.machine);
        const auto rule = rules.find(a.rule);
        const std::string title = a.rule.empty()                ? "No contact"
                                  : !eventTitle(a.rule).empty() ? eventTitle(a.rule)
                                  : rule == rules.end()         ? a.rule
                                                                : rule->second;
        out.push_back(
            {
                a, updraft::fleet::AuditEntry::clean(title, 200),
                updraft::fleet::AuditEntry::clean(name == names.end() ? a.machine.substr(0, 12) : name->second, 100)
            });
    }

    return out;
}

// ---- the API --------------------------------------------------------------------------------------------------------

bool AlertDesk::handle(const ResponderPtr& s, const Request& r, const std::string& who)
{
    using Handler = void (AlertDesk::*)(const ResponderPtr&, const Request&, const std::string&);

    struct Route
    {
        const char *method, *path;
        Handler handler;
    };

    static const Route routes[] =
    {
        {
            "GET",
            "/admin/alerts",
            &AlertDesk::list
        },
        {
            "POST",
            "/admin/alerts/acknowledge",
            &AlertDesk::acknowledge
        },
        {
            "POST",
            "/admin/alerts/silence",
            &AlertDesk::silence
        },
        {
            "GET",
            "/admin/alerts/settings",
            &AlertDesk::settings
        },
        {
            "PUT",
            "/admin/alerts/settings",
            &AlertDesk::change
        },
        {
            "POST",
            "/admin/alerts/test",
            &AlertDesk::test
        },
    };

    for (const Route& route : routes)
    {
        if (r.method != route.method || r.path != route.path)
        {
            continue;
        }

        m_contacts = m_machines.contacts();
        (this->*route.handler)(s, r, who);
        return true;
    }

    return false;
}

void AlertDesk::refuse(const ResponderPtr& s, const Request& r, int status, const std::string& why)
{
    m_audit.requestRefused(AuditLog::Refusal::Admin, r.path, why, Time::now());
    s->sendJson(status, Json().set("message", why).set("ok", false));
}

void AlertDesk::answer(const ResponderPtr& s, Json body)
{
    s->sendJson(200, body.set("ok", true), { { "Cache-Control", "no-store" } });
}

void AlertDesk::list(const ResponderPtr& s, const Request&, const std::string&)
{
    const TimePoint now = Time::now();
    std::vector<Alert> open = m_store.open();
    std::erase_if(open,
                  [](const Alert& a)
                  {
                      return a.raised.empty();
                  });
    const auto total = std::int64_t(open.size());
    std::reverse(open.begin(), open.end()); // the newest first

    if (open.size() > kMostListed)
    {
        open.resize(kMostListed);
    }

    const auto hushed = silenced(now);
    Json all = Json::Array{}, silences = Json::Array{};

    for (const auto& l : lines(open))
    {
        Json o = Json()
                     .set("id", l.alert.id)
                     .set("title", l.title)
                     .set("machine", l.alert.machine)
                     .set("name", l.machine)
                     .set("since", l.alert.since)
                     .set("raised", l.alert.raised)
                     .set("evidence", l.alert.evidence);

        if (!l.alert.rule.empty())
        {
            o.set("rule", l.alert.rule);
        }

        if (!l.alert.acknowledged.empty())
        {
            o.set("acknowledged", l.alert.acknowledged).set("acknowledged_by", l.alert.acknowledgedBy);
        }

        if (hushed.contains(l.alert.machine))
        {
            o.set("silenced", true);
        }

        all.push(std::move(o));
    }

    for (const auto& one : m_store.silences(now))
    {
        Json o = Json().set("until", one.until).set("by", one.by);
        silences.push(std::move(one.tag.empty() ? o.set("machine", one.machine) : o.set("tag", one.tag)));
    }

    const bool stuck = !m_receivers[0].trouble.empty() || !m_receivers[1].trouble.empty();
    answer(s, Json()
                  .set("alerts", std::move(all))
                  .set("total", total)
                  .set("silences", std::move(silences))
                  .set("on", m_settings.anything())
                  .set("told", m_settings.mail.on || m_settings.webhook.on)
                  .set("quiet", m_settings.quietAt(updraft::base::LocalTime::fromUtc(now).minuteOfDay()))
                  .set("stuck", stuck));
}

void AlertDesk::acknowledge(const ResponderPtr& s, const Request& r, const std::string& who)
{
    const auto body = HttpServer::parseObject(r.body);

    if (!body || (*body)["alerts"].size() == 0 || (*body)["alerts"].size() > kMostListed)
    {
        return refuse(s, r, 400, "expected {\"alerts\":[<id>, ...]}");
    }

    std::int64_t n = 0;

    for (const Json& id : (*body)["alerts"].array())
    {
        n += id.isNumber() && m_store.acknowledge(id.asInt(), updraft::fleet::AuditEntry::clean(who, 128), Time::now());
    }

    if (n > 0)
    {
        m_audit.changed("alerts-acknowledged", "", Json().set("alerts", n), Time::now());
        m_around.changed();
    }

    answer(s, Json().set("acknowledged", n)); // fewer than asked: the others are over
}

void AlertDesk::silence(const ResponderPtr& s, const Request& r, const std::string& who)
{
    const auto body = HttpServer::parseObject(r.body).value_or(Json());

    AlertStore::Silence one
    {
        body["machine"].asString(),
        body["tag"].asString(),
        body["until"].asString(),
        updraft::fleet::AuditEntry::clean(who, 128)
    };

    if (one.machine.empty() == one.tag.empty() || !body["until"].isString())
    {
        return refuse(s, r, 400, "expected {\"machine\" or \"tag\", \"until\"}");
    }

    if (!one.tag.empty() && !updraft::fleet::MachineTags::valid(one.tag))
    {
        return refuse(s, r, 400, "that is not a tag");
    }

    if (!one.machine.empty() && std::none_of(m_contacts.begin(), m_contacts.end(),
                                             [&](const auto& c)
                                             {
                                                 return c.id == one.machine;
                                             }))
    {
        return refuse(s, r, 404, "unknown machine");
    }

    if (!one.until.empty())
    {
        const auto until = Time::parseIso(one.until);

        if (!until || *until <= Time::now() || *until > Time::now() + std::chrono::days(kMaxSilentDays))
        {
            return refuse(s, r, 400, "until: a time from now to 90 days ahead");
        }

        one.until = Time::toIso(*until);
    }

    if (!m_store.silence(one))
    {
        return refuse(s, r, 500, "the server could not store it");
    }

    m_audit.changed("alerts-silenced", one.tag.empty() ? one.machine : "tag " + one.tag, Json().set("until", one.until),
                    Time::now());
    m_around.changed();
    answer(s);
}

// How soon silence is noticed, which depends on the machine: those with a live line are missed at once, the others when they don't ask.
AlertDesk::Json AlertDesk::reach() const
{
    std::int64_t live = 0, others = 0;
    int longest = 0;

    for (const auto& c : m_contacts)
    {
        const bool on = m_live.contains(c.id) || m_around.onLine(c.id);
        ++(on ? live : others);

        if (!on)
        {
            longest = std::max(longest, kMissedChecks * (c.intervalMinutes > 0 ? c.intervalMinutes : kUnknownInterval));
        }
    }

    return Json().set("live", live).set("others", others).set("others_minutes", longest);
}

void AlertDesk::settings(const ResponderPtr& s, const Request&, const std::string&)
{
    Json out = Json()
                   .set("settings", m_settings.toJson(false))
                   .set("reach", reach())
                   .set("clock", AlertMessage::clock(Time::toIso(Time::now())));

    for (const Receiver& r : m_receivers)
    {
        if (!r.trouble.empty())
        {
            out.set(std::string(r.name) + "_trouble", r.trouble);
        }
    }

    answer(s, std::move(out));
}

void AlertDesk::change(const ResponderPtr& s, const Request& r, const std::string& who)
{
    const auto body = HttpServer::parseObject(r.body);
    std::string why;
    auto next = AlertSettings::read(body ? *body : Json(), &why);

    if (next)
    {
        next->keepSecrets(m_settings);
        why = next->problem();
    }

    if (!why.empty())
    {
        return refuse(s, r, 400, why);
    }

    if (!m_store.save(*next, updraft::fleet::AuditEntry::clean(who, 128), Time::now()))
    {
        return refuse(s, r, 500, "the server could not store it");
    }

    m_settings = std::move(*next);
    m_all = true;

    for (Receiver& one : m_receivers)
    {
        one.next = {};
        one.trouble.clear();
        one.failures = 0;
    }

    m_audit.changed("alert-settings-changed", "",
                    Json()
                        .set("rules", std::int64_t(m_settings.rules.size()))
                        .set("contact", m_settings.contact.on)
                        .set("mail", m_settings.mail.on)
                        .set("webhook", m_settings.webhook.on),
                    Time::now());
    m_around.changed();
    settings(s, r, who);
}

void AlertDesk::test(const ResponderPtr& s, const Request& r, const std::string& who)
{
    const auto body = HttpServer::parseObject(r.body).value_or(Json());
    const bool hook = body["by"].asString() == "webhook";
    std::string why;
    AlertSender::Job job;

    if (auto to = AlertSettings::read(body["settings"], &why))
    {
        to->keepSecrets(m_settings);
        to->mail.on = !hook; // only what is tried has to be right
        to->webhook.on = hook;
        to->contact = {};
        to->quiet = {};
        why = to->problem();
        job.to = std::move(*to);
    }

    if (!why.empty() || (!hook && body["by"].asString() != "mail"))
    {
        return refuse(s, r, 400, why.empty() ? "expected {\"by\":\"mail\" or \"webhook\", \"settings\"}" : why);
    }

    job.webhook = hook;
    job.waitedFor = true;

    if (hook)
    {
        job.body = AlertMessage::trialBody(Time::now());
    }
    else
    {
        job.mail = AlertMessage::trial(job.to, Time::now());
    }

    job.done = [s](const std::string& reason)
    {
        reason.empty() ? answer(s) : s->sendJson(502, Json().set("message", reason).set("ok", false));
    };

    m_audit.changed("alerts-tested", hook ? "webhook" : "mail", Json(Json::Object{}), Time::now());

    if (!m_sender->send(std::move(job)))
    {
        refuse(s, r, 503, "others are being sent; try again in a moment");
    }

    (void)who;
}
