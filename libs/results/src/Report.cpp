#include "updraft/results/Report.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/results/Push.h"
#include "updraft/results/PushKind.h"
#include "updraft/results/RefusalWords.h"
#include "updraft/results/RingCount.h"
#include "updraft/results/Row.h"
#include "updraft/results/Sources.h"
#include "updraft/results/Summary.h"
#include "updraft/rollout/Answer.h"
#include "updraft/rollout/Evidence.h"
#include "updraft/rollout/Judge.h"

#include <algorithm>
#include <set>
#include <tuple>

namespace updraft::results
{

using base::Json;
using base::Text;
using State = Row::State;

// Retention says {"at", "reason", ...} about what it removed.
bool Report::marked(const Json& v)
{
    return v.size() > 0 || v.asBool(false);
}

bool Report::contains(const std::vector<std::string>& v, const std::string& x)
{
    return std::ranges::find(v, x) != v.end();
}

std::vector<std::string> Report::strings(const Json& a)
{
    std::vector<std::string> out;

    for (const Json& v : a.array())
    {
        if (v.isString())
        {
            out.push_back(v.asString());
        }
    }

    return out;
}

std::string Report::nameOf(const Json& m)
{
    for (const char* key : { "label", "hostname" })
    {
        if (const std::string& v = m[key].asString(); !v.empty())
        {
            return v;
        }
    }

    return "Machine " + m["id"].asString().substr(0, 8);
}

class Report::Reader
{
public:
    explicit Reader(const Sources& s)
        : m_s(s)
    {
        for (const Json& m : s.machines.array())
        {
            if (!m["id"].asString().empty())
            {
                m_machines[m["id"].asString()] = &m;
            }
        }
    }

    Report read()
    {
        for (const auto& [id, answer] : m_s.commands)
        {
            push(id, answer);
        }

        if (m_s.plan)
        {
            rollout(*m_s.plan);
        }

        if (m_s.plan)
        {
            m_out.title = m_s.plan->name;
        }
        else if (!m_out.pushes.empty())
        {
            m_out.title = m_out.pushes.size() == 1
                              ? m_out.pushes[0].title()
                              : m_out.pushes[0].title() + " and " + std::to_string(m_out.pushes.size() - 1) + " more";
        }

        const auto isBefore = [](const Row& a, const Row& b)
        {
            return std::tuple(a.ring, Text::lower(a.name), a.machine) <
                   std::tuple(b.ring, Text::lower(b.name), b.machine);
        };

        std::ranges::stable_sort(m_out.rows, isBefore);
        return std::move(m_out);
    }

private:
    const Json& machine(const std::string& id) const
    {
        static const Json none;
        const auto it = m_machines.find(id);
        return it == m_machines.end() ? none : *it->second;
    }

    // What the server says about the command, from its own answer or, with an older server, from the list.
    Json about(const std::string& id, const Json& answer) const
    {
        if (answer["action"].isString())
        {
            return answer;
        }

        for (const Json& c : m_s.list.array())
        {
            if (c["id"].asString() != id)
            {
                continue;
            }

            Json out = c;

            for (const char* key : { "subject", "file", "hosts", "product" })
            {
                if (const std::string& v = c[key].asString(); !v.empty())
                {
                    out.set("subject", v);
                    break;
                }
            }

            return out.set("sent", c["received"]);
        }

        return {};
    }

    void push(const std::string& id, const Json& answer)
    {
        const Json meta = about(id, answer);
        Push p;
        p.id = id;
        p.removed = marked(answer["removed"]);
        p.known = answer.isObject() && !p.removed;
        p.action = meta["action"].asString();
        p.subject = meta["subject"].asString();
        p.version = meta["version"].asString();
        p.sent = meta["sent"].asString();
        p.expires = meta["expires"].asString();
        p.expired = meta["expired"].asBool(false);
        std::map<std::string, const Json*> results;

        for (const Json& r : answer["machines"].array())
        {
            if (!r["machine"].asString().empty())
            {
                results[r["machine"].asString()] = &r;
            }
        }

        std::set<std::string> ids = targets(meta["targets"]);

        for (const auto& [m, r] : results)
        {
            ids.insert(m);
        }

        static const Json none;
        for (const std::string& m : ids)
        {
            const auto it = results.find(m);
            m_out.rows.push_back(row(p, m, it == results.end() ? none : *it->second, p.removed));
        }

        m_out.pushes.push_back(std::move(p));
    }

    std::set<std::string> targets(const Json& t) const
    {
        std::set<std::string> out;

        for (const std::string& m : strings(t["machines"]))
        {
            out.insert(m);
        }

        const std::vector<std::string> groups = strings(t["host_groups"]);
        for (const auto& [id, m] : m_machines)
        {
            const std::vector<std::string> in = strings((*m)["host_groups"]);
            const auto matches = [&](const std::string& g)
            {
                return contains(groups, g);
            };

            if (t["all"].asBool(false) || std::ranges::any_of(in, matches))
            {
                out.insert(id);
            }
        }

        return out;
    }

    Row row(const Push& p, const std::string& id, const Json& r, bool removed) const
    {
        Row out;
        const Json& m = machine(id);
        const std::string& presence = m["presence"].asString();
        out.command = p.id;
        out.action = p.action;
        out.machine = id;
        out.name = m.isObject() ? nameOf(m) : "Machine " + id.substr(0, 8);
        out.offline = presence != "Online" && presence != "Stale";
        out.code = r["code"].asString();

        for (const Json& pr : m["products"].array())
        {
            if (pr["product"].asString() == p.subject)
            {
                out.version = pr["installed"].asString();
            }
        }

        outcome(p, r, &out);
        numbers(r, &out);
        out.text = textOf(p, r, out, removed || marked(r["output_removed"]) || marked(r["removed"]));
        return out;
    }

    void outcome(const Push& p, const Json& r, Row* o) const
    {
        if (!r.isObject())
        {
            noAnswer(p, o);
            return;
        }

        const std::string& word = r["outcome"].asString();
        const auto set = [o](State s, bool settled, std::string reason = {})
        {
            o->state = s;
            o->settled = settled;
            o->reason = std::move(reason);
        };

        if (word == "refused")
        {
            return set(State::Refused, true, o->code);
        }

        if (word == "failed")
        {
            return set(State::Failed, true, o->code);
        }

        if (word != "applied")
        {
            noAnswer(p, o);
            return;
        }

        if (PushKind::of(p.action).text == PushKind::Text::InstallLog)
        {
            return install(p, r, o);
        }

        if (r["final"].asBool(false))
        {
            return set(State::Succeeded, true);
        }

        const bool gone = p.expired && o->offline; // it can't say any more, or not for as long as anyone would wait
        if (gone && !o->code.empty())
        {
            return set(State::NoAnswer, true, "it went offline before it finished");
        }

        if (o->code == "queued")
        {
            return set(State::Queued, false);
        }

        if (o->code == "paused")
        {
            return set(State::Paused, false);
        }

        if (o->code == "started")
        {
            return set(State::Running, false);
        }

        set(State::Succeeded, true); // an older agent's result for an action that is over at once
    }

    static void noAnswer(const Push& p, Row* o)
    {
        o->state = State::NoAnswer;
        o->settled = p.expired || !p.known;
        o->reason = p.removed  ? "the server removed this command and its results"
                    : !p.known ? "the server no longer has this command"
                    : p.expired
                        ? (o->offline ? "offline until the command expired" : "the command expired before it answered")
                    : o->offline ? "offline"
                                 : "not yet";
    }

    // "applied" only says the agent took the job. How it ended comes from its log, else from its reports, else from the
    // version it says it has.
    void install(const Push& p, const Json& r, Row* o) const
    {
        const auto set = [o](State s, bool settled, std::string reason = {})
        {
            o->state = s;
            o->settled = settled;
            o->reason = std::move(reason);
        };

        std::string ended = r["install"].asString();
        std::string code;

        if (ended.empty())
        {
            const auto it = m_s.installs.find(p.id);
            if (it != m_s.installs.end())
            {
                for (const Json& x : it->second["results"].array())
                {
                    if (x["machine"].asString() == o->machine && x["at"].asString() >= p.sent)
                    {
                        ended = x["outcome"].asString();
                        code = x["code"].asString();
                    }
                }
            }
        }

        if (ended == "succeeded")
        {
            return set(State::Succeeded, true);
        }

        if (ended == "failed")
        {
            return set(State::Failed, true, code.empty() ? o->code : code);
        }

        if (ended == "rolledback")
        {
            return set(State::Failed, true, "rolled back");
        }

        if (ended == "running")
        {
            return set(p.expired && o->offline ? State::NoAnswer : State::Running, p.expired && o->offline,
                       p.expired && o->offline ? "it went offline before it finished" : "");
        }

        if (ended == "paused" || o->code == "paused")
        {
            return set(State::Paused, false);
        }

        if (ended == "held")
        {
            return set(State::Unconfirmed, true, "held on the machine");
        }

        if (ended == "handed-off")
        {
            return set(State::Unconfirmed, true, "handed to the vendor's installer");
        }

        const auto have = base::Version::parse(o->version);
        const auto want = base::Version::parse(p.version);
        if (have && want && *have == *want)
        {
            return set(State::Succeeded, true, "it reports " + o->version);
        }

        set(State::Unconfirmed, p.expired || (p.action != "install" && r["final"].asBool(false)),
            o->version.empty() ? "taken; nothing says how it ended" : "taken; it still reports " + o->version);
    }

    static void numbers(const Json& r, Row* o)
    {
        const auto from = base::Time::parseIso(r["started"].asString());
        const auto to = base::Time::parseIso(r["received"].asString());
        if (o->ran() && from && to && *to >= *from)
        {
            o->seconds = std::chrono::duration_cast<std::chrono::seconds>(*to - *from).count();
        }

        o->stored = std::max<std::int64_t>(0, r["output_bytes"].asInt(0));

        if (const auto n = r["bytes"].integer(); n && *n >= 0)
        {
            o->printed = *n;
        }

        if (!r["final"].asBool(false))
        {
            return;
        }

        if (const auto e = r["exit_code"].integer())
        {
            o->exitCode = int(*e);
        }

        o->timedOut = r["timed_out"].asBool(false);
        o->checks = int(r["checks"].size());

        for (const Json& c : r["checks"].array())
        {
            if (!c["pass"].asBool(false))
            {
                o->failedChecks.push_back(c["name"].asString());
            }
        }

        if (o->state == State::Failed && o->code == "check")
        {
            o->reason = "check " + Text::join(o->failedChecks, ", ");
        }
    }

    static Row::Text textOf(const Push& p, const Json& r, const Row& o, bool removed)
    {
        const PushKind::Text kind = PushKind::of(p.action).text;

        if (!r.isObject() || o.state == State::Refused || (kind == PushKind::Text::None && o.stored == 0))
        {
            return Row::Text::None;
        }

        if (removed)
        {
            return o.stored == 0 ? Row::Text::Removed : Row::Text::Incomplete; // some may have arrived after
        }

        if (kind == PushKind::Text::InstallLog && r["install"].asString().empty() && o.stored == 0)
        {
            return Row::Text::LogsOff;
        }

        if (!o.settled)
        {
            return Row::Text::Pending;
        }

        if (r["truncated"].asBool(false))
        {
            return Row::Text::Truncated;
        }

        if (o.printed > o.stored)
        {
            return Row::Text::Incomplete;
        }

        return o.stored == 0 ? Row::Text::Empty : Row::Text::Complete;
    }

    // staged rollouts: who is healthy, failed, refused or waiting is the judge's word, not worked out again here.

    void rollout(const rollout::Plan& plan)
    {
        const rollout::Inventory inv = rollout::Inventory::fromJson(m_s.machines);
        std::string why;
        const auto seen = rollout::Evidence::read(plan, m_s.rollout, inv, &why);

        for (Row& r : m_out.rows)
        {
            r.ring = plan.ringOf(r.command, r.machine);
        }

        if (!seen)
        {
            m_out.rolloutProblem = why;
            return;
        }

        const rollout::Verdict v = rollout::Judge::evaluate(plan, *seen);

        for (int i = 0; i <= v.current; ++i)
        {
            const rollout::RingState& s = v.rings[std::size_t(i)];
            m_out.rings.push_back(
                { plan.ringName(i), s.healthy, s.failed, s.refused, s.waiting, s.waitingEstimate, s.waitingKnown });
        }

        std::map<std::string, Row*> rows;

        for (Row& r : m_out.rows)
        {
            rows[r.machine] = &r;
        }

        for (const rollout::Answer& a : seen->answers)
        {
            const auto it = rows.find(a.machine);
            if (it != rows.end())
            {
                judge(a, it->second);
            }
            else if (plan.version)
            {
                m_out.rows.push_back(policyRow(plan, a));
            }
        }

        m_out.finishedPlan = plan.finished.has_value();

        for (int i = 0; plan.version && i <= v.current; ++i)
        {
            // whom the judge waits for and no row stands for
            RingCount& c = m_out.rings[std::size_t(i)];
            auto matches = [i](const Row& r)
            {
                return r.ring == i && r.state == State::Unconfirmed;
            };

            const auto named = std::ranges::count_if(m_out.rows, std::move(matches));
            c.unnamed = std::max(0, c.waiting - int(named));
        }
    }

    static void judge(const rollout::Answer& a, Row* r)
    {
        using O = rollout::Answer::Outcome;
        r->ring = a.ring;

        if (a.outcome == O::Healthy)
        {
            r->state = State::Succeeded;
            r->settled = true;
            return;
        }

        if (a.outcome == O::Failed)
        {
            r->state = State::Failed;
            r->settled = true;

            if (r->reason.empty())
            {
                r->reason = a.detail;
            }

            return;
        }

        if (a.outcome == O::Refused)
        {
            r->state = State::Refused;
            r->settled = true;
            return;
        }

        // waiting for the judge: it finished but is offline now, was cancelled, or is no longer on the version
        if (r->state == State::Succeeded || r->state == State::Failed || r->state == State::Refused)
        {
            r->state = State::Unconfirmed;
            r->reason = "waiting: " + a.detail;
        }
    }

    // An install the signed policy caused: there is no command, only what the machine reported.
    Row policyRow(const rollout::Plan& plan, const rollout::Answer& a) const
    {
        Push p;
        p.action = "install";
        p.subject = plan.version->product;
        p.version = plan.version->version;
        Row r = row(p, a.machine, Json(), false);
        r.code = a.detail;
        r.state = State::Unconfirmed;
        r.settled = false;
        r.reason = "waiting: " + a.detail;
        r.text = Row::Text::LogsOff; // until the machine's list of installs says it has a log

        if (a.outcome == rollout::Answer::Outcome::Healthy)
        {
            r.reason.clear();
        }
        else if (a.outcome == rollout::Answer::Outcome::Failed)
        {
            r.reason = a.detail;
        }

        judge(a, &r);
        return r;
    }

    const Sources& m_s;
    std::map<std::string, const Json*> m_machines;
    Report m_out;
};

Report Report::read(const Sources& s)
{
    return Reader(s).read();
}

Summary Report::summary(int ring) const
{
    Summary s;
    std::vector<std::pair<std::int64_t, std::string>> times;

    for (const Row& r : rows)
    {
        if (ring >= 0 && r.ring != ring)
        {
            continue;
        }

        ++s.machines;
        s.finished += r.settled;
        ++s.states[r.state];

        if (r.ran() && r.exitCode)
        {
            ++s.exitCodes[*r.exitCode];
        }

        if (r.seconds)
        {
            times.emplace_back(*r.seconds, r.name);
        }

        if (!r.failedChecks.empty())
        {
            s.failedChecks.push_back(r.name + ": " + Text::join(r.failedChecks, ", "));
        }
    }

    for (std::size_t i = 0; !finishedPlan && i < rings.size(); ++i)
    {
        if (ring >= 0 && int(i) != ring)
        {
            continue;
        }

        s.unnamed += rings[i].unnamed;
        s.unnamedEstimate = s.unnamedEstimate || (rings[i].waitingEstimate && rings[i].unnamed > 0);
        s.unnamedUnknown = s.unnamedUnknown || !rings[i].waitingKnown;
    }

    if (times.empty())
    {
        return s;
    }

    std::ranges::sort(times);
    s.typicalSeconds = times[(times.size() - 1) / 2].first;
    s.slowestSeconds = times.back().first;
    s.slowest = times.back().second;
    return s;
}

int Report::exitCode(int ring) const
{
    const Summary s = summary(ring);

    if (s.count(State::Failed) > 0)
    {
        return kFailed;
    }

    return s.complete() && s.count(State::Succeeded) == s.machines ? 0 : kNoAnswer;
}

} // namespace updraft::results
