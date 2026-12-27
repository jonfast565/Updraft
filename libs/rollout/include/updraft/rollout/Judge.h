#pragma once
#include "updraft/rollout/Evidence.h"

#include <chrono>

namespace updraft::rollout
{

enum class Phase
{
    Ready,
    Waiting,
    Soaking,
    Halted,
    Done
};

// One ring as the plan stands now.
struct UPDRAFT_ROLLOUT_EXPORT RingState
{
    enum class State
    {
        Planned,
        Next,
        Waiting,
        Soaking,
        Passed,
        Halted
    };
    State state = State::Planned;
    int healthy = 0, failed = 0, refused = 0;
    int waiting = 0;                // not answered, offline, running or unknown: never counted as healthy
    bool waitingEstimate = false;   // a policy percentage: about this many
    bool waitingKnown = true;       // false: an earlier policy percentage, whose size nobody can know
    std::chrono::seconds left{ 0 }; // while soaking

    int answers() const { return healthy + failed; }

    std::string stateText() const;
};

struct UPDRAFT_ROLLOUT_EXPORT Verdict
{
    Phase phase = Phase::Ready;
    int current = -1;   // the newest signed ring; -1 before the first
    int next = -1;      // the ring that could be signed next; -1 when there is none
    std::string reason; // one or two sentences for a person
    int haltedRing = -1;
    bool newHalt = false;           // the plan does not record this halt yet
    std::chrono::seconds left{ 0 }; // while soaking
    std::vector<RingState> rings;   // one per ring of the plan

    bool canApprove() const { return phase == Phase::Ready && next >= 0; }

    bool canOverride() const
    {
        return next > 0 && (phase == Phase::Halted || phase == Phase::Waiting || phase == Phase::Soaking);
    }

    std::vector<int> failures() const; // per signed ring: what an override would accept
    std::string phaseName() const;     // "ready", "waiting", "soaking", "halted", "done"
    std::string phaseText() const;     // "Ready for ring 2", "Halted", ...
};

// The state machine: the plan and what is known at one moment in, what may happen next out. Pure: no clock, files or
// network, and it changes nothing. It decides only whether a ring MAY be signed; signing takes a person and their key.
//
//   Ready    the next ring may be signed
//   Waiting  the newest ring has too few answers to judge
//   Soaking  enough answers, within the guard rail, but not for long enough yet
//   Halted   a signed ring passed its guard rail; stays so, whatever is reported later, until an override
//   Done     every ring was signed, answered and soaked
//
// Each ring is judged by its own machines and its own guard rail, so a good early ring cannot hide a bad later one, and
// a late failure in an early ring still halts.
class UPDRAFT_ROLLOUT_EXPORT Judge
{
public:
    static Verdict evaluate(const Plan& p, const Observation& o);
    // Writes what must not be forgotten into the plan: a new halt, the end, and what became of commands whose sending
    // was interrupted. True when the plan changed and should be saved.
    static bool record(Plan* p, const Observation& o);
    // Takes commands out of the newest ring that the server does not have, so their machines can be named again. A ring
    // left empty is unsigned again; if it had overridden a halt, the halt is back.
    static void forgetSends(Plan* p, const std::vector<std::string>& commands, base::TimePoint now);
    // Takes the newest ring back when the policy with that serial, which carried it, can never be published.
    static bool forgetRing(Plan* p, std::int64_t policySerial, base::TimePoint now);
    static std::string haltNote(const Plan& p);          // what a halt does, what it does not, and the ways back
    static std::string duration(std::chrono::seconds s); // "3 h 20 min"
    // How long a command may stay unconfirmed before the server's not knowing it means it never arrived.
    static constexpr std::chrono::minutes kSendGrace{ 10 };

private:
    static bool tripped(const Plan& p, int ring, const RingState& s);
    static std::string haltText(const Plan& p, int ring, const RingState& s);
    static std::optional<base::TimePoint> judgedSince(const Plan& p, int ring, const Observation& o);
    static void tally(const Observation& o, Verdict* v);
    static void judgeCurrent(const Plan& p, const Observation& o, Verdict* v);
    static std::string waitingText(const Plan& p, const Verdict& v);
    static bool settleSends(Plan* p, const Observation& o);
};

} // namespace updraft::rollout
