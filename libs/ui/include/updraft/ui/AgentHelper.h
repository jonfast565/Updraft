// +--------------------------------------------------------------------------------------------------+
// | File:        AgentHelper.h                                                                       |
// | Description: Runs updraftd for something this window may not do itself: with an administrator's  |
// |              rights where the agent is the whole computer's.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/ui/Export.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::ui
{

// Runs updraftd for something this window may not do itself: with an administrator's rights where the agent is the
// whole computer's. What it is to do travels in a file only this person can read, with its hash as an argument, so
// nobody can put another one in its place.
class UPDRAFT_UI_EXPORT AgentHelper
{
public:
    struct Job
    {
        std::string program; // updraftd
        std::string verb;    // "settings-apply", "enroll"
        std::string option;  // the one that takes the file: "--changes"
        std::vector<std::string> args;
        std::string text;      // of that file
        std::string prompt;    // what for (Mac)
        bool everybody = true; // the whole computer's agent: an administrator is asked for
    };

    struct Result
    {
        bool ok = false;
        bool denied = false;
        int code = -1;
        std::string output; // what it said, or why it did not run
    };

    using Run = std::function<Result(const Job&)>; // blocks while the person is asked
    static Result run(const Job& job);
    // The updraftd that came with this window, "" when there is none.
    static std::string installed();
    static bool isOwn(const std::string& program); // this person's only: no administrator is needed
    // `run` on a thread of its own; `then` is called on the window's.
    static void start(const Run& run, Job job, std::function<void(const Result&)> then);
};

} // namespace updraft::ui
