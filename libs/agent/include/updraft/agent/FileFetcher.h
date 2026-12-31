// +--------------------------------------------------------------------------------------------------+
// | File:        FileFetcher.h                                                                       |
// | Description: One signed fetch command: a file into the owner's downloads folder, checked against |
// |              the signed size and SHA-256.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/agent_run/OutputChunker.h"
#include "updraft/agent_run/ScriptChunk.h"
#include "updraft/agent_run/ScriptRunner.h"
#include "updraft/base/Result.h"
#include "updraft/fleet/Fetch.h"
#include "updraft/io/Timer.h"
#include "updraft/transfer/DownloadManager.h"
#include "updraft/transfer/DownloadProgress.h"

#include <functional>
#include <memory>
#include <string>
#include <thread>

namespace updraft::agent
{

// One signed fetch command: a file into the owner's downloads folder, checked against the signed size and SHA-256.
// It has a DownloadManager of its own with no request factory, so the update source's credentials never go to a fetch
// host, and a large file never holds up an update. Progress goes out as text lines (the command's output); the result
// says applied (downloaded, or already there: code "present") or failed with a short code. Scheduler thread only.
class UPDRAFT_AGENT_EXPORT FileFetcher
{
public:
    static constexpr std::int64_t kDiskMargin = std::int64_t(1) << 30; // left free after the file
    static constexpr int kProgressEverySec = 5;

    struct Result
    {
        std::string outcome; // applied | failed
        std::string code;    // "" | present | exists | disk | hash | size | host | network | io | cancelled
        std::string detail;
        std::int64_t bytes = 0;
    };

    struct Host
    {
        std::function<void(const ScriptChunk&)> chunk;
        std::function<void(const Result&)> done;
    };

    struct Options
    {
        std::int64_t maxBytesPerSec = 0;
        std::size_t maxOutput = 1024 * 1024;
        std::int64_t lastSeq = 0; // a fetch resumed after a restart goes on numbering its output
    };

    FileFetcher(io::HttpClient& http, io::Scheduler& scheduler, AgentConfig::Downloads config, Options options,
                Host host);
    ~FileFetcher();
    FileFetcher(const FileFetcher&) = delete;
    FileFetcher& operator=(const FileFetcher&) = delete;

    // Why this machine will not take the fetch at all: downloads-off, host or size ("" = it will).
    static std::string refusal(const AgentConfig::Downloads& config, const fleet::Fetch& fetch);
    static std::string sizeText(std::int64_t bytes); // "4.7 GiB"
    void start(const fleet::Fetch& fetch);
    // Ends it as failed ("cancelled"); the .part file is kept, so a later fetch of the same signed file resumes it.
    void cancel();
    // Stops the transfer and keeps the .part file; resume() goes on from it with a Range request, re-hashing what is
    // already there, so the signed size and SHA-256 are checked over the whole file as before. False when it is not
    // downloading (checking a file already in place, or finished).
    bool pause();
    bool resume();

    bool paused() const { return m_paused; }

    std::int64_t lastSeq() const { return m_chunks.seq(); }

private:
    static std::int64_t nowSec();

    std::string dest() const { return m_config.dir + "/" + m_fetch.name; }

    void checkExisting();
    void onExisting(bool matches);
    void download();
    void onProgress(const DownloadProgress& p);
    void onFailed(const base::Error& e);
    void line(const std::string& text, bool error = false);
    void finish(Result r);
    static std::string codeFor(const base::Error& e);
    static ScriptRunner::Options chunkOptions(const Options& options, std::function<void(ScriptChunk)> onChunk);

    io::Scheduler& m_scheduler;
    AgentConfig::Downloads m_config;
    Host m_host;
    fleet::Fetch m_fetch;
    DownloadManager m_downloads;
    io::Timer m_ticker;
    ScriptRunner::Options m_chunkOptions; // before m_chunks, which keeps a reference to it
    OutputChunker m_chunks;
    std::thread m_hasher; // compares a file already in place, off the scheduler thread
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);
    int m_id = 0;
    std::int64_t m_lastLineAt = -1;
    std::int64_t m_lastReceived = 0;
    bool m_done = false;
    bool m_paused = false;
};

} // namespace updraft::agent
