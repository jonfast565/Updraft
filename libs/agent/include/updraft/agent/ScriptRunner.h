#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/Command.h"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// One piece of a script's output, in the order it was printed. `seq` counts from 1 per run.
struct UPDRAFT_AGENT_EXPORT ScriptChunk
{
    std::int64_t seq = 0;
    std::string stream; // out | err
    std::string data;
};

struct UPDRAFT_AGENT_EXPORT ScriptResult
{
    struct Check
    {
        std::string name;
        bool pass = false;
    };

    bool started = false;
    bool timedOut = false;
    bool cancelled = false;
    bool crashed = false;
    int exitCode = -1;
    std::int64_t bytes = 0; // everything the script printed, sent or not
    bool truncated = false; // more than the cap: the rest was not sent
    std::vector<Check> checks;
    std::string error; // why it did not start (not sent: it may name paths)

    bool checksPass() const;
    // applied when it exited 0 and every check held; otherwise failed with a short code.
    std::string outcome() const;
    std::string code() const; // "" | start | timeout | cancelled | crash | exit | check
};

// Runs the script of a verified run-script command: the body goes to a private (0700) scratch folder, which is deleted
// afterwards, and the interpreter runs it without a shell, with a scrubbed environment and the command's time limit (time
// spent paused does not count). The script leads a process group of its own, so a stop or timeout ends what it started. Output
// is handed over as it arrives, in chunks of at most `chunkBytes` or every `flushMs`, so a caller can stream it.
class UPDRAFT_AGENT_EXPORT ScriptRunner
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
    // The program and arguments that run `file` with `interpreter`; empty program when the interpreter is not on this system.
    static std::vector<std::string> commandLine(const std::string& interpreter, const std::string& file,
                                                const std::string& os);
    static std::string fileName(const std::string& interpreter);
    static std::string findInterpreter(const std::string& name, const std::string& os);
    // "" when `interpreter` can run here, else the refusal code that names it ("no-perl").
    static std::string missing(const std::string& interpreter, const std::string& os);

private:
    static void evaluate(const fleet::Script& script, const std::string& captured, const Options& options,
                         ScriptResult* r);
    static bool checkHolds(const fleet::ScriptCheck& c, const std::string& captured, const ScriptResult& r,
                           const Options& options);
};

// Collects output into chunks: a chunk ends at `chunkBytes`, when the stream changes, or when `flushMs` has passed.
class UPDRAFT_AGENT_EXPORT OutputChunker
{
public:
    using Clock = std::chrono::steady_clock;

    OutputChunker(const ScriptRunner::Options& o)
        : m_o(o),
          m_seq(o.lastSeq),
          m_started(Clock::now())
    {}

    void add(std::string_view stream, std::string_view data);
    void tick();   // flushes a chunk that has waited long enough
    void finish(); // flushes whatever is left

    std::int64_t bytes() const { return m_bytes; }

    std::int64_t seq() const { return m_seq; }

    bool truncated() const { return m_bytes > std::int64_t(m_o.maxOutput); }

    const std::string& captured() const { return m_captured; } // what was handed over, for output-contains checks

private:
    void flush();
    const ScriptRunner::Options& m_o;
    std::string m_stream, m_pending, m_captured;
    std::int64_t m_bytes = 0, m_seq;
    Clock::time_point m_started;
};

} // namespace updraft::agent
