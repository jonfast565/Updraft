// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptRunner.h                                                                      |
// | Description: Runs the script of a verified run-script command: the body goes to a private (0700) |
// |              scratch folder, which is deleted afterwards, and the interpreter runs it without a  |
// |              shell, with a scrubbed environment and the command's time limit (time spent paused  |
// |              does not count).                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptResult.h"
#include "updraft/base/Process.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/ScriptCheck.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <string>
#include <utility>
#include <vector>

namespace updraft::agent
{

class OutputChunker;

// Runs the script of a verified run-script command: the body goes to a private (0700) scratch folder, which is deleted
// afterwards, and the interpreter runs it without a shell, with a scrubbed environment and the command's time limit
// (time spent paused does not count). The script leads a process group of its own, so a stop or timeout ends what it
// started. Output is handed over as it arrives, in chunks of at most `chunkBytes` or every `flushMs`, so a caller can
// stream it.
class UPDRAFT_AGENT_RUN_EXPORT ScriptRunner
{
public:
    struct Options
    {
        std::string os;                      // macos | linux | windows
        std::size_t maxOutput = 1024 * 1024; // output past this is counted but not handed over
        std::size_t chunkBytes = 16 * 1024;
        int flushMs = 2000;
        const std::atomic<bool>* cancel = nullptr;
        // While set, the script and every process it started are stopped (its process group; Windows: its job object)
        // and its time limit stands still. onPaused says when that has happened, on the running thread.
        const std::atomic<bool>* pause = nullptr;
        std::function<void(bool paused)> onPaused;
        std::function<void(ScriptChunk)> onChunk; // called on the running thread
        std::int64_t lastSeq = 0; // chunks are numbered from lastSeq + 1 (a resumed fetch goes on numbering)
        std::vector<std::pair<std::string, std::string>>
            extraEnv; // added to the scrubbed environment (UPDRAFT_DOWNLOADS)
    };

    static ScriptResult run(const fleet::Script& script, const Options& options);
    // The program and arguments that run `file` with `interpreter`; empty program when the interpreter is not on this
    // system.
    static std::vector<std::string> commandLine(const std::string& interpreter, const std::string& file,
                                                const std::string& os);
    static std::string fileName(const std::string& interpreter);
    static std::string findInterpreter(const std::string& name, const std::string& os);
    // "" when `interpreter` can run here, else the refusal code that names it ("no-perl").
    static std::string missing(const std::string& interpreter, const std::string& os);

private:
    // `options` and `chunks` have to outlive what is returned.
    static base::Process::Options processOptions(const Options& options, int timeoutSec, const std::string& folder,
                                                 OutputChunker& chunks);
    static void evaluate(const fleet::Script& script, const std::string& captured, const Options& options,
                         ScriptResult* r);
    static bool checkHolds(const fleet::ScriptCheck& c, const std::string& captured, const ScriptResult& r,
                           const Options& options);
};

} // namespace updraft::agent
