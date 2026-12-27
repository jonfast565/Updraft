#include "updraft/rollout/Judge.h"

#include <algorithm>

namespace updraft::rollout
{

using std::chrono::seconds;
using State = RingState::State;

std::string RingState::stateText() const
{
    switch (state)
    {
    case State::Planned:
        return "Not approved";
    case State::Next:
        return "Next";
    case State::Waiting:
        return "Waiting";
    case State::Soaking:
        return "Soaking";
    case State::Passed:
        return "Passed";
    case State::Halted:
        return "Halted";
    }

    return {};
}

std::vector<int> Verdict::failures() const
{
    std::vector<int> out;

    for (int i = 0; i <= current; ++i)
    {
        out.push_back(rings[std::size_t(i)].failed);
    }

    return out;
}

std::string Verdict::phaseName() const
{
    switch (phase)
    {
    case Phase::Ready:
        return "ready";
    case Phase::Waiting:
        return "waiting";
    case Phase::Soaking:
        return "soaking";
    case Phase::Halted:
        return "halted";
    case Phase::Done:
        return "done";
    }

    return {};
}

std::string Verdict::phaseText() const
{
    switch (phase)
    {
    case Phase::Ready:
        return current < 0 ? "Not started" : "Ready for ring " + std::to_string(next + 1);
    case Phase::Waiting:
        return "Waiting for results";
    case Phase::Soaking:
        return "Soaking";
    case Phase::Halted:
        return "Halted";
    case Phase::Done:
        return "Done";
    }

    return {};
}

std::string Judge::haltNote(const Plan& p)
{
    const bool more = p.approvedRings.size() < p.rings.size();
    const std::string stops =
        std::string(more ? "The halt stops further rings."
                         : "Every ring is already approved, so there is nothing left to stop.") +
        " It does not undo the machines already changed, and machines of the approved rings that have not taken the change yet still can. ";

    if (!p.version)
    {
        return stops + "A command can't be called back; push another one to repair what it did.";
    }

    return stops +
           "To take the version back for good, recall it. A roll back by command holds only until a machine's next policy check, because the ring stays approved.";
}

std::string Judge::duration(seconds s)
{
    const std::int64_t minutes = (s.count() + 59) / 60;

    if (minutes < 60)
    {
        return std::to_string(minutes) + " min";
    }

    if (minutes < 48 * 60)
    {
        return std::to_string(minutes / 60) + " h" + (minutes % 60 ? " " + std::to_string(minutes % 60) + " min" : "");
    }

    return std::to_string(minutes / (24 * 60)) + " d" +
           (minutes / 60 % 24 ? " " + std::to_string(minutes / 60 % 24) + " h" : "");
}

void Judge::tally(const Observation& o, Verdict* v)
{
    for (const Answer& a : o.answers)
    {
        if (a.ring < 0 || a.ring > v->current)
        {
            continue;
        }

        RingState& s = v->rings[std::size_t(a.ring)];
        s.healthy += a.outcome == Answer::Outcome::Healthy;
        s.failed += a.outcome == Answer::Outcome::Failed;
        s.refused += a.outcome == Answer::Outcome::Refused;
        s.waiting += a.outcome == Answer::Outcome::Waiting;
    }

    for (int i = 0; i <= v->current; ++i)
    {
        RingState& s = v->rings[std::size_t(i)];
        const int reach = std::size_t(i) < o.reach.size() ? o.reach[std::size_t(i)] : -1;
        s.waitingKnown = reach >= 0;
        s.waitingEstimate = reach >= 0 && i == v->current && o.reachEstimate;
        s.waiting = std::max(s.waiting, reach - s.healthy - s.failed - s.refused);
        s.state = State::Passed;
    }
}

// The failures an override accepted no longer count against that ring, but one more makes the whole rate count again.
bool Judge::tripped(const Plan& p, int ring, const RingState& s)
{
    const GuardRail& g = p.rings[std::size_t(ring)].guard;
    int accepted = 0;

    for (const ApprovedRing& r : p.approvedRings)
    {
        if (r.override && std::size_t(ring) < r.override->acceptedFailures.size())
        {
            accepted = std::max(accepted, r.override->acceptedFailures[std::size_t(ring)]);
        }
    }

    if (s.answers() < g.minResults || s.failed <= accepted)
    {
        return false;
    }

    return std::int64_t(s.failed) * 100 > std::int64_t(g.maxFailurePercent) * s.answers();
}

std::string Judge::haltText(const Plan& p, int ring, const RingState& s)
{
    const int rate = int((std::int64_t(s.failed) * 100 + s.answers() / 2) / s.answers());
    return p.ringName(ring) + ": " + std::to_string(s.failed) + " of the " + std::to_string(s.answers()) +
           " machines that answered failed (" + std::to_string(rate) + "%); the guard rail allows " +
           std::to_string(p.rings[std::size_t(ring)].guard.maxFailurePercent) + "%.";
}

// Since when the ring has had enough answers: the healthy hours count from there, not from the signature, so a ring
// nobody has installed yet does not age. Nothing here can lie before the signature.
std::optional<base::TimePoint> Judge::judgedSince(const Plan& p, int ring, const Observation& o)
{
    std::vector<base::TimePoint> times;

    for (const Answer& a : o.answers)
    {
        if (a.ring == ring && (a.outcome == Answer::Outcome::Healthy || a.outcome == Answer::Outcome::Failed))
        {
            times.push_back(a.at);
        }
    }

    const std::size_t need = std::size_t(p.rings[std::size_t(ring)].guard.minResults);

    if (times.size() < need)
    {
        return std::nullopt;
    }

    std::sort(times.begin(), times.end());
    return std::max(times[need - 1], p.approvedRings[std::size_t(ring)].at);
}

std::string Judge::waitingText(const Plan& p, const Verdict& v)
{
    const RingState& s = v.rings[std::size_t(v.current)];
    const ApprovedRing& r = p.approvedRings[std::size_t(v.current)];
    const int need = p.rings[std::size_t(v.current)].guard.minResults;
    const std::string name = p.ringName(v.current);

    if (p.command && r.sends.empty())
    {
        return name + " added no machines, so there is nothing to judge it by.";
    }

    std::string text = name + " has " + std::to_string(s.answers()) + " of the " + std::to_string(need) +
                       " results it needs before it is judged.";

    const int most = s.answers() + s.waiting;
    if (s.waitingKnown && !s.waitingEstimate && most < need)
    {
        text += " Only " + std::to_string(most) + " of its machines can still answer.";
    }

    return text;
}

void Judge::judgeCurrent(const Plan& p, const Observation& o, Verdict* v)
{
    RingState& s = v->rings[std::size_t(v->current)];
    const auto since = judgedSince(p, v->current, o);

    if (!since)
    {
        s.state = State::Waiting;
        v->phase = Phase::Waiting;
        v->reason = waitingText(p, *v);
        return;
    }

    // A clock that went backwards gives no credit: the whole soak is still to come.
    const seconds soak = std::chrono::minutes(p.rings[std::size_t(v->current)].soakMinutes);
    const seconds healthy = std::max(seconds(0), std::chrono::duration_cast<seconds>(o.now - *since));
    if (healthy < soak)
    {
        s.state = State::Soaking;
        s.left = v->left = soak - healthy;
        v->phase = Phase::Soaking;
        v->reason = p.ringName(v->current) + " is within its guard rail and must stay so for another " +
                    duration(v->left) + ".";
        return;
    }

    v->phase = v->next < 0 ? Phase::Done : Phase::Ready;
    v->reason = v->next < 0 ? "Every ring was approved and stayed within its guard rail."
                            : p.ringName(v->current) + " stayed within its guard rail. " + p.ringName(v->next) +
                                  " can be approved.";
}

Verdict Judge::evaluate(const Plan& p, const Observation& o)
{
    Verdict v;
    v.rings.resize(p.rings.size());
    v.current = int(p.approvedRings.size()) - 1;
    v.next = p.approvedRings.size() < p.rings.size() ? v.current + 1 : -1;

    if (v.next >= 0)
    {
        v.rings[std::size_t(v.next)].state = State::Next;
    }

    if (v.current < 0)
    {
        v.reason = "Nothing is approved yet. " + p.ringName(0) + " can be approved.";
        return v;
    }

    tally(o, &v);

    if (p.finished)
    {
        v.phase = Phase::Done;
        v.reason = "Every ring was approved and stayed within its guard rail. A finished rollout is no longer watched.";
        return v;
    }

    int bad = p.halt ? p.halt->ring : -1;

    for (int i = 0; bad < 0 && i <= v.current; ++i)
    {
        if (tripped(p, i, v.rings[std::size_t(i)]))
        {
            bad = i;
        }
    }

    if (bad < 0)
    {
        judgeCurrent(p, o, &v);
        return v;
    }

    v.phase = Phase::Halted;
    v.haltedRing = bad;
    v.newHalt = !p.halt;
    v.rings[std::size_t(bad)].state = State::Halted;
    v.reason = p.halt ? p.halt->reason : haltText(p, bad, v.rings[std::size_t(bad)]);
    return v;
}

// A command is written into the plan before it is sent, so a crash in between can never send it twice. Here it becomes
// confirmed once the server lists it, or is taken out when the server still doesn't know it after the grace time.
bool Judge::settleSends(Plan* p, const Observation& o)
{
    if (p->version || !p->started())
    {
        return false;
    }

    ApprovedRing& last = p->approvedRings.back();

    if (last.sends.empty())
    {
        return false;
    }

    bool changed = false;

    for (Send& s : last.sends)
    {
        if (s.confirmed || std::find(o.known.begin(), o.known.end(), s.command) == o.known.end())
        {
            continue;
        }

        s.confirmed = changed = true;
    }

    if (o.now - last.at < kSendGrace)
    {
        return changed;
    }

    std::vector<std::string> lost;

    for (const Send& s : last.sends)
    {
        if (!s.confirmed)
        {
            lost.push_back(s.command);
        }
    }

    if (lost.empty())
    {
        return changed;
    }

    forgetSends(p, lost, o.now);
    return true;
}

void Judge::forgetSends(Plan* p, const std::vector<std::string>& commands, base::TimePoint now)
{
    if (!p->started())
    {
        return;
    }

    ApprovedRing& last = p->approvedRings.back();
    const int ring = int(p->approvedRings.size()) - 1;
    const std::size_t lost =
        std::erase_if(last.sends,
                      [&](const Send& s)
                      {
                          return std::find(commands.begin(), commands.end(), s.command) != commands.end();
                      });

    if (lost == 0)
    {
        return;
    }

    p->note(now, std::to_string(lost) + " command(s) of " + p->ringName(ring) +
                     " did not reach the server; their machines were sent nothing.");

    if (!last.sends.empty())
    {
        return;
    }

    const bool overHalt = last.override && last.override->phase == "halted";
    p->approvedRings.pop_back();

    if (overHalt)
    {
        p->halt = Halt
        {
            now, ring - 1, "The rollout was halted, and the ring approved over that halt did not reach the server."
        };
    }
}

bool Judge::forgetRing(Plan* p, std::int64_t policySerial, base::TimePoint now)
{
    if (!p->version || !p->started() || p->approvedRings.back().policySerial != policySerial)
    {
        return false;
    }

    const int ring = int(p->approvedRings.size()) - 1;
    const bool overHalt = p->approvedRings.back().override && p->approvedRings.back().override->phase == "halted";
    p->note(now, p->ringName(ring) + " was not published: somebody else changed the policy first.");
    p->approvedRings.pop_back();
    p->finished.reset();

    if (overHalt)
    {
        p->halt =
            Halt{ now, ring - 1, "The rollout was halted, and the ring approved over that halt was not published." };
    }

    return true;
}

bool Judge::record(Plan* p, const Observation& o)
{
    bool changed = settleSends(p, o);
    const Verdict v = evaluate(*p, o);

    if (v.newHalt)
    {
        p->halt = Halt{ o.now, v.haltedRing, v.reason };
        p->note(o.now, "Halted. " + v.reason);
        return true;
    }

    if (v.phase != Phase::Done || p->finished)
    {
        return changed;
    }

    p->finished = o.now;
    p->note(o.now, "Finished. " + v.reason);
    return true;
}

} // namespace updraft::rollout
