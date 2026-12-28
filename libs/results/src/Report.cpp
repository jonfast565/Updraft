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
        if (const std::string& one = m[key].asString(); !one.empty())
        {
            return one;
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

    static std::string subjectOf(const Json& command)
    {
        for (const char* key : { "subject", "file", "hosts", "product" })
        {
            if (const std::string& one = command[key].asString(); !one.empty())
            {
                return one;
            }
        }

        return {};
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

            if (const std::string subject = subjectOf(c); !subject.empty())
            {
                out.set("subject", subject);
            }

            return out.set("sent", c["received"]);
        }

        return {};
    }

    void push(const std::string& id, const Json& answer)
    {
        const Json meta = about(id, answer);
        Push currentPush;
        currentPush.id = id;
        currentPush.removed = marked(answer["removed"]);
        currentPush.known = answer.isObject() && !currentPush.removed;
        currentPush.action = meta["action"].asString();
        currentPush.subject = meta["subject"].asString();
        currentPush.version = meta["version"].asString();
        currentPush.sent = meta["sent"].asString();
        currentPush.expires = meta["expires"].asString();
        currentPush.expired = meta["expired"].asBool(false);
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

            m_out.rows.push_back(row(currentPush, m, it == results.end() ? none : *it->second, currentPush.removed));
        }

        m_out.pushes.push_back(std::move(currentPush));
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
        const Json& json = machine(id);
        const std::string& presence = json["presence"].asString();
        out.command = p.id;
        out.action = p.action;
        out.machine = id;
        out.name = json.isObject() ? nameOf(json) : "Machine " + id.substr(0, 8);
        out.offline = presence != "Online" && presence != "Stale";
        out.code = r["code"].asString();

        for (const Json& pr : json["products"].array())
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

    // How a machine reported that its install ended, and the code it gave: the last of its reports since the push.
    std::pair<std::string, std::string> reported(const Push& p, const std::string& machine) const
    {
        std::pair<std::string, std::string> found;
        const auto it = m_s.installs.find(p.id);

        if (it == m_s.installs.end())
        {
            return found;
        }

        for (const Json& result : it->second["results"].array())
        {
            if (result["machine"].asString() == machine && result["at"].asString() >= p.sent)
            {
                found = { result["outcome"].asString(), result["code"].asString() };
            }
        }

        return found;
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
            std::tie(ended, code) = reported(p, o->machine);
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

        if (const auto bytes = r["bytes"].integer(); bytes && *bytes >= 0)
        {
            o->printed = *bytes;
        }

        if (!r["final"].asBool(false))
        {
            return;
        }

        if (const auto exitCode = r["exit_code"].integer())
        {
            o->exitCode = int(*exitCode);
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

        const rollout::Verdict verdict = rollout::Judge::evaluate(plan, *seen);

        for (int i = 0; i <= verdict.current; ++i)
        {
            const rollout::RingState& state = verdict.rings[std::size_t(i)];

            m_out.rings.push_back(
            {
                plan.ringName(i), state.healthy, state.failed, state.refused, state.waiting, state.waitingEstimate,
                state.waitingKnown
            });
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

        for (int i = 0; plan.version && i <= verdict.current; ++i)
        {
            // whom the judge waits for and no row stands for
            RingCount& count = m_out.rings[std::size_t(i)];

            auto matches = [i](const Row& r)
            {
                return r.ring == i && r.state == State::Unconfirmed;
            };

            const auto named = std::ranges::count_if(m_out.rows, std::move(matches));

            count.unnamed = std::max(0, count.waiting - int(named));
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
        Push currentPush;
        currentPush.action = "install";
        currentPush.subject = plan.version->product;
        currentPush.version = plan.version->version;
        Row currentRow = row(currentPush, a.machine, Json(), false);
        currentRow.code = a.detail;
        currentRow.state = State::Unconfirmed;
        currentRow.settled = false;
        currentRow.reason = "waiting: " + a.detail;
        currentRow.text = Row::Text::LogsOff; // until the machine's list of installs says it has a log

        if (a.outcome == rollout::Answer::Outcome::Healthy)
        {
            currentRow.reason.clear();
        }
        else if (a.outcome == rollout::Answer::Outcome::Failed)
        {
            currentRow.reason = a.detail;
        }

        judge(a, &currentRow);
        return currentRow;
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
    Summary summary;
    std::vector<std::pair<std::int64_t, std::string>> times;

    for (const Row& r : rows)
    {
        if (ring >= 0 && r.ring != ring)
        {
            continue;
        }

        ++summary.machines;
        summary.finished += r.settled;
        ++summary.states[r.state];

        if (r.ran() && r.exitCode)
        {
            ++summary.exitCodes[*r.exitCode];
        }

        if (r.seconds)
        {
            times.emplace_back(*r.seconds, r.name);
        }

        if (!r.failedChecks.empty())
        {
            summary.failedChecks.push_back(r.name + ": " + Text::join(r.failedChecks, ", "));
        }
    }

    for (std::size_t i = 0; !finishedPlan && i < rings.size(); ++i)
    {
        if (ring >= 0 && int(i) != ring)
        {
            continue;
        }

        summary.unnamed += rings[i].unnamed;
        summary.unnamedEstimate = summary.unnamedEstimate || (rings[i].waitingEstimate && rings[i].unnamed > 0);
        summary.unnamedUnknown = summary.unnamedUnknown || !rings[i].waitingKnown;
    }

    if (times.empty())
    {
        return summary;
    }

    std::ranges::sort(times);
    summary.typicalSeconds = times[(times.size() - 1) / 2].first;
    summary.slowestSeconds = times.back().first;
    summary.slowest = times.back().second;
    return summary;
}

int Report::exitCode(int ring) const
{
    const Summary currentSummary = summary(ring);

    if (currentSummary.count(State::Failed) > 0)
    {
        return kFailed;
    }

    return currentSummary.complete() && currentSummary.count(State::Succeeded) == currentSummary.machines ? 0
                                                                                                          : kNoAnswer;
}

} // namespace updraft::results
