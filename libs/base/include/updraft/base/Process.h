#pragma once
#include "updraft/base/Export.h"

#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base {

// Runs a program to completion and collects what it printed. The child reads nothing (stdin is the null device).
class UPDRAFT_BASE_EXPORT Process {
public:
    struct Options {
        int timeoutMs = 10 * 60 * 1000;   // then the child is killed
        bool mergeStderr = true;          // stderr joins stdout in `output`; otherwise it is the parent's stderr
        bool discardOutput = false;       // stdout and stderr go to the null device (`output` stays empty)
        std::function<bool()> cancelled;  // polled while the child runs; true kills it
    };
    struct Outcome {
        bool started = false;
        bool timedOut = false;
        bool crashed = false;             // ended by a signal (POSIX) or an exception code (Windows)
        bool cancelled = false;           // killed because Options::cancelled said so
        int exitCode = -1;
        std::string output;
        std::string error;                // why it did not start or finish
        bool ok() const { return started && !timedOut && !cancelled && !crashed && exitCode == 0; }
    };

    // `program` without a folder is looked up in PATH, like a shell does.
    static Outcome run(const std::string &program, const std::vector<std::string> &args, const Options &options);
    static Outcome run(const std::string &program, const std::vector<std::string> &args) { return run(program, args, Options{}); }

    // A command line split into words the way Qt's splitCommand does it: any Unicode space separates, double quotes
    // group, three double quotes in a row are one literal quote. Single quotes are ordinary characters.
    static std::vector<std::string> splitCommand(std::string_view command);
    // The first executable file called `name` in PATH (or `name` itself when it has a folder and is executable); "" if none.
    static std::string findExecutable(const std::string &name);
    // The folder of the running program, symlinks resolved; "" when the OS does not say.
    static std::string executableDir();
};

} // namespace updraft::base
