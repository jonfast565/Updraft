// +--------------------------------------------------------------------------------------------------+
// | File:        Housekeeper.h                                                                       |
// | Description: The server's background thread: a sweep at start and then every kSweepEvery, in     |
// |              batches with a pause between them, and once a minute the counts the record still    |
// |              owes (refusals not listed, exports that failed).                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "AuditExport.h"
#include "AuditLog.h"
#include "Retention.h"

#include <condition_variable>
#include <functional>
#include <mutex>
#include <thread>

// The server's background thread: a sweep at start and then every kSweepEvery, in batches with a pause between them,
// and once a minute the counts the record still owes (refusals not listed, exports that failed). It takes the database
// lock for one batch at a time, so a request waits for one batch at most.
class Housekeeper
{
public:
    static constexpr std::chrono::minutes kSweepEvery{ 15 };
    static constexpr std::chrono::milliseconds kBetweenBatches{ 20 };
    static constexpr std::chrono::seconds kTick{ 60 };

    Housekeeper(std::mutex& database, Retention& retention, AuditLog& audit, AuditExport* exporter,
                std::function<void()> everyTick = {})
        : m_database(database),
          m_retention(retention),
          m_audit(audit),
          m_export(exporter),
          m_everyTick(std::move(everyTick))
    {}

    ~Housekeeper();
    Housekeeper(const Housekeeper&) = delete;
    Housekeeper& operator=(const Housekeeper&) = delete;

    void start();

private:
    using Clock = std::chrono::steady_clock;
    void run();
    bool sleep(std::chrono::milliseconds howLong); // false when it is time to stop
    bool sweep();                                  // likewise
    void noteSweep();
    void notes(bool closing);

    std::mutex& m_database;
    Retention& m_retention;
    AuditLog& m_audit;
    AuditExport* m_export;             // null = nothing is exported
    std::function<void()> m_everyTick; // once a minute, under the database lock
    std::int64_t m_overCap = 0;
    std::mutex m_lock;
    std::condition_variable m_wake;
    bool m_stop = false;
    std::thread m_thread;
};
