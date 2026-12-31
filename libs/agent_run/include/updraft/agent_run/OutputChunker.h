// +--------------------------------------------------------------------------------------------------+
// | File:        OutputChunker.h                                                                     |
// | Description: Collects output into chunks: a chunk ends at `chunkBytes`, when the stream changes, |
// |              or when `flushMs` has passed.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/ScriptRunner.h"

#include <chrono>
#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::agent
{

// Collects output into chunks: a chunk ends at `chunkBytes`, when the stream changes, or when `flushMs` has passed.
class UPDRAFT_AGENT_RUN_EXPORT OutputChunker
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
    static std::size_t completeUtf8(std::string_view s);

    void flush();
    const ScriptRunner::Options& m_o;
    std::string m_stream;
    std::string m_pending;
    std::string m_captured;
    std::int64_t m_bytes = 0;
    std::int64_t m_seq;
    Clock::time_point m_started;
};

} // namespace updraft::agent
