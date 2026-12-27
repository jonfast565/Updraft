// +--------------------------------------------------------------------------------------------------+
// | File:        DownloadManager.h                                                                   |
// | Description: Resumable, verifying downloader.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/io/HttpClient.h"
#include "updraft/io/HttpRequest.h"
#include "updraft/io/Scheduler.h"
#include "updraft/transfer/DownloadProgress.h"
#include "updraft/transfer/DownloadRequest.h"
#include "updraft/transfer/Export.h"

#include <cstdint>
#include <deque>
#include <functional>
#include <map>
#include <memory>
#include <string>

namespace updraft
{

class StateDb;

// Resumable, verifying downloader.
// - Resumes from an existing .part file with an HTTP Range request (re-hashing the bytes already on disk),
//   restarting cleanly if the server ignores the range.
// - Retries network errors, 408/429/5xx with exponential backoff.
// - SHA-256 is computed while streaming; the .part file is renamed only after size and hash match.
// - Redirects are followed manually (base::Redirect); Authorization is dropped on cross-origin hops.
// - With a StateDb, progress is persisted so downloads can resume after a restart via resume(id); supply a request
//   factory to re-attach auth headers.
// Runs on `scheduler`'s thread, through `http` (both must outlive it). Events are called on that thread; an event
// handler must not destroy the manager.
class UPDRAFT_TRANSFER_EXPORT DownloadManager
{
public:
    struct Options
    {
        int maxAttempts = 5;
        int baseRetryDelayMs = 1000;
        int maxRetryDelayMs = 60000;
        int maxConcurrent = 2;
        std::int64_t maxBytesPerSec = 0; // 0 = unlimited
        int progressIntervalMs = 200;
        int transferTimeoutMs = 30000; // inactivity timeout applied when the request sets none
        bool retryMismatch =
            true; // false: a wrong size or hash fails at once (a large file is not fetched again and again)
    };
    enum class State
    {
        Queued,
        Active,
        Waiting,
        Done,
        Failed,
        Cancelled
    };

    struct Events
    {
        std::function<void(const DownloadProgress&)> progress;
        std::function<void(int id, State)> stateChanged;
        std::function<void(int id, const std::string& path)> finished;
        std::function<void(int id, const base::Error&)> failed;
    };

    using RequestFactory = std::function<io::HttpRequest(const std::string& url)>;

    DownloadManager(io::HttpClient& http, io::Scheduler& scheduler, StateDb* db = nullptr);
    ~DownloadManager();
    DownloadManager(const DownloadManager&) = delete;
    DownloadManager& operator=(const DownloadManager&) = delete;

    void setOptions(const Options& o) { m_options = o; }

    const Options& options() const { return m_options; }

    void setRequestFactory(RequestFactory f) { m_factory = std::move(f); }

    void setEvents(Events e) { m_events = std::move(e); }

    int enqueue(const DownloadRequest& req); // 0 when it cannot be recorded
    // Resume a download persisted in the StateDb (e.g. after a daemon restart).
    bool resume(int id);
    // Stops the transfer; the .part file is kept so a later resume() continues from it.
    void cancel(int id);
    State state(int id) const;

private:
    struct Task;

    static std::int64_t msSince(std::chrono::steady_clock::time_point t);

    void schedulePump();
    void pump();
    void start(Task& t);
    void startRequest(Task& t, const io::HttpRequest& req, int hopsLeft);
    void armThrottle(Task& t);
    void onResponseHead(Task& t);
    bool acceptPartial(Task& t);
    bool acceptFull(Task& t);
    void redirect(Task& t, const io::HttpRequest& req, int hopsLeft);
    void readAvailable(Task& t, std::int64_t budget);
    bool writeChunk(Task& t, const std::string& chunk);
    void onReplyFinished(Task& download, const base::Error* error);
    void onRangeRefused(Task& download); // 416
    void onBadStatus(Task& download, int status);
    void completeOrFail(Task& t);
    void retryOrFail(Task& t, const base::Error& e);
    void fail(Task& t, const base::Error& e);
    void setState(Task& t, State s, const std::string& error = {});
    void emitProgress(Task& t, bool force);
    void persist(Task& t, const std::string& error = {});
    void closeReply(Task& t);
    bool openPart(Task& t, bool truncate);
    Task* task(int id);
    std::int64_t retryDelayMs(int attempts) const;

    io::HttpClient& m_http;
    io::Scheduler& m_s;
    StateDb* m_db;
    Options m_options;
    RequestFactory m_factory;
    Events m_events;
    std::map<int, std::unique_ptr<Task>> m_tasks;
    std::deque<int> m_queue;
    int m_nextLocalId = 1;
    bool m_pumpPosted = false;
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true); // posted callbacks check it
};

} // namespace updraft
