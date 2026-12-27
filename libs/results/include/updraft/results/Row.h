// +--------------------------------------------------------------------------------------------------+
// | File:        Row.h                                                                               |
// | Description: One machine's part in a push.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/results/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::results
{

// One machine's part in a push.
struct UPDRAFT_RESULTS_EXPORT Row
{
    enum class State
    {
        Succeeded,
        Failed,
        Refused,     // the agent said no: nothing ran
        Unconfirmed, // the agent took it, but nothing says how it ended
        Running,
        Queued,
        Paused,
        NoAnswer,
    };
    // What can be said about its output. Each is told apart from "it printed nothing".
    enum class Text
    {
        None,
        Empty,
        Complete,
        Truncated,
        Incomplete,
        Removed,
        LogsOff,
        Pending,
        Fetching,
        NotFetched,
        Sealed,
        Unchecked,
        Forged,
        ServerOpened,
        ServerPart, // of a script no person signed: the server opened it, and could have changed it
        Unproven
    }; // clear text, and nothing shows that it isn't of a script

    // name: what the console calls it
    std::string command;
    std::string action;
    std::string machine;
    std::string name;
    int ring = -1; // of a staged rollout
    State state = State::NoAnswer;
    bool settled = false; // nothing more is expected from it
    bool offline = false;
    // the agent's code; a few words for a person
    std::string code;
    std::string reason;
    std::optional<int> exitCode;
    bool timedOut = false;
    int checks = 0;
    std::vector<std::string> failedChecks;
    std::optional<std::int64_t> seconds; // from its first report to its last, as the server saw them
    std::string version;                 // installs: what it reports now
    // bytes: said by the agent (-1 = not said), kept by the server
    std::int64_t printed = -1;
    std::int64_t stored = 0;
    Text text = Text::None;
    bool part = false; // Unproven: and not all of it
    std::string log;   // an install log with an id of its own (a signed policy's installs)
    // keys into the TextStore, once fetched; "" = nothing on that stream
    std::string out;
    std::string err;

    bool answered() const { return state != State::NoAnswer; }

    bool ran() const { return state == State::Succeeded || state == State::Failed; }

    bool byServer() const
    {
        return text == Text::ServerOpened || text == Text::ServerPart || text == Text::Unproven;
    } // nothing but its word

    bool hasText() const
    {
        return text == Text::Complete || text == Text::Truncated || text == Text::Incomplete ||
               text == Text::Unchecked || text == Text::Forged || (byServer() && !(out.empty() && err.empty()));
    }

    std::string stateText() const;          // "Succeeded", "Failed (exit code 3)", "No answer (offline)"
    std::string textNote() const;           // why there is no output, or not all of it; "" when it is whole
    static std::string stateName(State s);  // "succeeded", "no-answer": the names in files
    static std::string stateLabel(State s); // "Succeeded", "No answer"
    static std::string textName(Text t);    // "complete", "truncated", "removed"
    static const std::vector<State>& states();

    static std::string plural(std::int64_t n, const char* one);
};

} // namespace updraft::results
