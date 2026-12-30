// +--------------------------------------------------------------------------------------------------+
// | File:        Process.h                                                                           |
// | Description: Runs other programs with limits on time and output, and can cancel, pause or leave  |
// |              them.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Environment.h"
#include "updraft/base/Export.h"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

class UPDRAFT_BASE_EXPORT Process
{
public:
    static constexpr std::size_t kMaxInput = 512; // what every pipe takes at once, before anybody reads it

    struct Options
    {
        int timeoutMs = 10 * 60 * 1000; // then the child is killed
        bool mergeStderr = true;        // stderr joins stdout in `output`; otherwise it is the parent's stderr
        bool discardOutput = false;     // stdout and stderr go to the null device (`output` stays empty)
        bool discardStderr = false;     // with mergeStderr off: stderr goes to the null device, not the parent's
        bool captureStderr = false;     // with mergeStderr off: stderr is kept apart, in `errorOutput`
        bool forwardOutput = false;     // stdout and stderr are the parent's (`output` stays empty)
        std::size_t maxOutput = 0;      // more output than this kills the child (outputTooLarge); 0 = no limit
        std::string workingDir;         // "" = the parent's
        // What the child reads from stdin, then its end; "" = the null device. Only short answers to a tool that asks
        // (kMaxInput), and not on Windows: there a child that needs them doesn't start.
        std::string input;
        std::function<bool()> cancelled;                // polled while the child runs; true kills it
        std::optional<Environment> environment;         // replaces the parent's whole environment
        std::function<void(std::string_view)> onOutput; // gets each piece of output as it arrives; `output` stays empty
        std::function<void(std::string_view)> onErrorOutput; // the same for captured stderr; `errorOutput` stays empty
        std::function<void(std::int64_t)> onStarted;         // the child's process id, once it is running
        bool stopAtExit = false; // POSIX: stop reading once the program exits, though a process it left behind
                                 // (vmrun's VM) still holds the pipes; otherwise reading goes on to their end
        // The child and everything it starts are one unit: POSIX, its own process group (cancel, timeout and pause
        // reach the whole group); Windows, a job object (TerminateJobObject; every process in it is suspended).
        bool processGroup = false;
        // Polled with `cancelled` (about every 100 ms); while true the child is stopped (SIGSTOP / SIGCONT to its
        // group, or NtSuspendProcess on each process in its job) and the time does not count against timeoutMs. Only
        // the thread that runs the child signals it, so a reaped child's process id is never signalled.
        std::function<bool()> paused;
        // Polled like `cancelled`; once true, run() returns at once and the child goes on by itself: for a program that
        // is ending and must neither wait for a long tool nor cut it off half way. Its result is lost.
        std::function<bool()> leave;
        std::function<void(bool paused)>
            onPauseChanged; // on the running thread, once the child is stopped or going again
    };

    struct Outcome
    {
        bool started = false;
        bool timedOut = false;
        bool crashed = false;        // ended by a signal (POSIX) or an exception code (Windows)
        bool cancelled = false;      // killed because Options::cancelled said so
        bool outputTooLarge = false; // killed for printing more than Options::maxOutput
        int exitCode = -1;
        std::string output;
        std::string errorOutput; // stderr, with Options::captureStderr
        std::string error;       // why it did not start or finish

        bool ok() const { return started && !timedOut && !cancelled && !outputTooLarge && !crashed && exitCode == 0; }
    };

    // `program` without a folder is looked up in PATH, like a shell does.
    static Outcome run(const std::string& program, const std::vector<std::string>& args, const Options& options);

    static Outcome run(const std::string& program, const std::vector<std::string>& args)
    {
        return run(program, args, Options{});
    }

    // Starts a program that outlives this one (its own session; the parent's stdout and stderr; stdin the null
    // device) and does not wait for it. False with a reason when it cannot start.
    static bool startDetached(const std::string& program, const std::vector<std::string>& args,
                              const std::string& workingDir, std::string* err);
    // The same, with `env` as the program's whole environment.
    static bool startDetached(const std::string& program, const std::vector<std::string>& args,
                              const std::string& workingDir, const Environment& env, std::string* err);

    // The same for a program that runs for long: what it prints goes to `logFile` (made anew, for the owner only) and
    // it gets none of this process's other open files (macOS), so it holds no port of ours. Windows: no log.
    static bool startDetached(const std::string& program, const std::vector<std::string>& args,
                              const std::string& workingDir, const Environment& env, const std::string& logFile,
                              std::string* err);

    // A command line split into words the way Qt's splitCommand does it: any Unicode space separates, double quotes
    // group, three double quotes in a row are one literal quote. Single quotes are ordinary characters.
    static std::vector<std::string> splitCommand(std::string_view command);
    // Where Windows finds a program given by its bare name: the system's folders, then those of `path` (PATH) that are
    // whole; never the folder of this program nor the current one. "" when it is nowhere. Pure, so that it is tested
    // anywhere.
    static std::string windowsProgram(const std::string& name, const std::string& systemFolder, const std::string& path,
                                      const std::function<bool(const std::string&)>& isFile);
    // The first executable file called `name` in PATH (or `name` itself when it has a folder and is executable); "" if
    // none.
    static std::string findExecutable(const std::string& name);
    // The running program and its folder, symlinks resolved; "" when the OS does not say.
    static std::string executablePath();
    // This program's arguments after argv[0], as UTF-8. Windows: from the UTF-16 command line (argv is in the ANSI
    // code page there); elsewhere argv as given.
    static std::vector<std::string> arguments(int argc, char** argv);
    static std::string executableDir();
    static std::int64_t currentPid();
    // Whether a process with this id exists (POSIX: also one we may not signal); false for pid <= 0.
    static bool isAlive(std::int64_t pid);
    // Whether Options::paused can stop a child here (Windows: ntdll has NtSuspendProcess and NtResumeProcess).
    static bool canPause();
    // One Windows command line from argv, quoted the way CommandLineToArgvW / the MSVC runtime split it back.
    static std::string windowsCommandLine(const std::vector<std::string>& args);

private:
    static bool isExecutableFile(const std::filesystem::path& p);
    static std::vector<std::filesystem::path> candidates(const std::filesystem::path& p);
    static std::string firstExecutable(const std::filesystem::path& given); // of its candidates; "" if none is one
    static std::string firstWithEnding(const std::string& path, const std::vector<std::string>& endings,
                                       const std::function<bool(const std::string&)>& isFile);
    static std::string windowsArgument(const std::string& argument); // quoted where it has to be
};

} // namespace updraft::base
