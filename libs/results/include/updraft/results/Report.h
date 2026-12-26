#pragma once
#include "updraft/results/PushKinds.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/rollout/Judge.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::results {

// One machine's part in a push.
struct UPDRAFT_RESULTS_EXPORT Row {
    enum class State {
        Succeeded, Failed,
        Refused,        // the agent said no: nothing ran
        Unconfirmed,    // the agent took it, but nothing says how it ended
        Running, Queued, Paused,
        NoAnswer,
    };
    // What can be said about its output. Each is told apart from "it printed nothing".
    enum class Text { None, Empty, Complete, Truncated, Incomplete, Removed, LogsOff, Pending, Fetching, NotFetched, Sealed, Unchecked, Forged,
                      ServerOpened, ServerPart,     // of a script no person signed: the server opened it, and could have changed it
                      Unproven };                   // clear text, and nothing shows that it isn't of a script

    std::string command, action, machine, name;   // name: what the console calls it
    int ring = -1;                                // of a staged rollout
    State state = State::NoAnswer;
    bool settled = false;                         // nothing more is expected from it
    bool offline = false;
    std::string code, reason;                     // the agent's code; a few words for a person
    std::optional<int> exitCode;
    bool timedOut = false;
    int checks = 0;
    std::vector<std::string> failedChecks;
    std::optional<std::int64_t> seconds;          // from its first report to its last, as the server saw them
    std::string version;                          // installs: what it reports now
    std::int64_t printed = -1, stored = 0;        // bytes: said by the agent (-1 = not said), kept by the server
    Text text = Text::None;
    bool part = false;                            // Unproven: and not all of it
    std::string log;                              // an install log with an id of its own (a signed policy's installs)
    std::string out, err;                         // keys into the TextStore, once fetched; "" = nothing on that stream

    bool answered() const { return state != State::NoAnswer; }
    bool ran() const { return state == State::Succeeded || state == State::Failed; }
    bool byServer() const { return text == Text::ServerOpened || text == Text::ServerPart || text == Text::Unproven; }   // nothing but its word
    bool hasText() const { return text == Text::Complete || text == Text::Truncated || text == Text::Incomplete || text == Text::Unchecked || text == Text::Forged || (byServer() && !(out.empty() && err.empty())); }
    std::string stateText() const;                // "Succeeded", "Failed (exit code 3)", "No answer (offline)"
    std::string textNote() const;                 // why there is no output, or not all of it; "" when it is whole
    static std::string stateName(State s);        // "succeeded", "no-answer": the names in files
    static std::string stateLabel(State s);       // "Succeeded", "No answer"
    static std::string textName(Text t);          // "complete", "truncated", "removed"
    static const std::vector<State> &states();
};

// One signed command of the set.
struct UPDRAFT_RESULTS_EXPORT Push {
    std::string id, action, subject, version, sent, expires;
    bool expired = false;
    bool known = true;       // false: the server does not have it (any more)
    bool removed = false;    // it had it, and removed it with its results (retention)
    std::string title() const;   // "Script", "Install acme 2.1.0"
};

struct UPDRAFT_RESULTS_EXPORT Summary {
    int machines = 0, finished = 0;
    // A signed policy's rollout: the machines the judge still waits for that nobody can name (only their agents know who
    // is in a percentage). They are not in `machines`.
    int unnamed = 0;
    bool unnamedEstimate = false, unnamedUnknown = false;
    std::map<Row::State, int> states;
    std::map<int, int> exitCodes;                 // of the machines that ran
    std::optional<std::int64_t> typicalSeconds, slowestSeconds;   // typical: the median
    std::string slowest;                          // the machine's name
    std::vector<std::string> failedChecks;        // "web01: disk, nginx"
    bool complete() const { return machines > 0 && finished == machines && unnamed == 0 && !unnamedUnknown; }
    int count(Row::State s) const { const auto it = states.find(s); return it == states.end() ? 0 : it->second; }
    std::string progress() const;                 // "41 of 45 finished, 3 running, 1 no answer"
    std::string outcomes() const;                 // "38 succeeded, 3 failed, 1 refused"
};

// A ring's counts exactly as rollout::Judge has them: the page that judges the rollout and this one never disagree.
struct UPDRAFT_RESULTS_EXPORT RingCount {
    std::string name;
    int healthy = 0, failed = 0, refused = 0, waiting = 0;
    bool waitingEstimate = false, waitingKnown = true;
    int unnamed = 0;                              // of the waiting ones, those that have no row
    std::string text() const;                     // "Ring 1 (5%): 3 healthy, 1 failed, 0 refused, 2 waiting"
};

// The server's answers a report is made from; anything missing is simply not known.
struct Sources {
    std::vector<std::pair<std::string, base::Json>> commands;   // id, GET /admin/commands/<id>/machines (null: not there)
    base::Json list;                                            // the array of GET /admin/commands (older servers say less above)
    base::Json machines;                                        // the array of GET /admin/machines
    std::map<std::string, base::Json> installs;                 // id of an install, GET /admin/rollout?product=&version=
    std::optional<rollout::Plan> plan;                          // a staged rollout as a whole...
    base::Json rollout;                                         // ...and GET rollout::Evidence::path
};

// What a push, or several, or a staged rollout came to on every machine it was for. Reads untrusted answers: a field of
// the wrong type is as good as absent, and unknown is never a success.
class UPDRAFT_RESULTS_EXPORT Report {
public:
    std::vector<Push> pushes;
    std::vector<Row> rows;                        // by ring, then name
    std::vector<RingCount> rings;
    std::string title;
    std::string rolloutProblem;                   // why the rings can't be judged
    bool finishedPlan = false;                    // a rollout that is over: whoever is still silent is no longer waited for

    static Report read(const Sources &s);
    Summary summary(int ring = -1) const;         // all rings, or one
    bool complete() const { return summary().complete(); }
    // 0 all succeeded · 3 some failed · 4 some did not run or never answered · (5 is the caller's: it stopped waiting)
    int exitCode(int ring = -1) const;
    static constexpr int kFailed = 3;
    static constexpr int kNoAnswer = 4;
    static constexpr int kTimedOut = 5;
    static std::string nameOf(const base::Json &machine);   // as the console shows it

private:
    class Reader;
};

} // namespace updraft::results
