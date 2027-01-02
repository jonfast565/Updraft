// +--------------------------------------------------------------------------------------------------+
// | File:        FileJobs.h                                                                          |
// | Description: The file operations that approved commands asked for: puts each into the machine's  |
// |              queue, brings its files from the fleet server's shelf or takes them there, and says |
// |              what became of it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/MachineFiles.h"
#include "updraft/files/Courier.h"
#include "updraft/files/ParcelOut.h"
#include "updraft/files/Shelf.h"
#include "updraft/fleet/Command.h"
#include "updraft/fleet/FileJobBook.h"
#include "updraft/fleet/MachineLetter.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"
#include "updraft/model/Trust.h"

#include <chrono>
#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::agent
{

// The file operations that approved commands asked for: puts each into the machine's queue, brings its files from the
// fleet server's shelf or takes them there, and says what became of it. What it needs for that is kept until it is
// over, so that a job goes on after a restart. For the engine's thread, except as a courier.
class UPDRAFT_AGENT_RUN_EXPORT FileJobs : public files::Courier, public std::enable_shared_from_this<FileJobs>
{
public:
    struct Host
    {
        std::function<std::shared_ptr<files::Shelf>(const std::string& command)> shelf; // any thread
        std::function<std::string()> load;
        std::function<void(const std::string& text)> keep; // where only the agent reads it
        fleet::MachineLetter::Sign sign;
        std::function<void(const std::string& command, const std::string& outcome, const std::string& code)> ended;
        std::string machine;
    };

    static constexpr std::chrono::seconds kAgain{ 60 }; // for those that found nobody

    FileJobs(io::Scheduler& scheduler, MachineFiles& files, Host host)
        : m_scheduler(scheduler),
          m_files(files),
          m_host(std::move(host)),
          m_timer(scheduler)
    {}

    void begin(); // goes on with what was there before

    std::string add(const fleet::Command& c, const std::string& by,
                    const Trust& trust);          // a refusal code, "" = it is in the queue
    bool waits(const std::string& command) const; // for others, or its turn
    void look();                                  // at the queue: what is over is told

    std::shared_ptr<Incoming> incoming(const files::Operation& operation) override;
    std::shared_ptr<Outgoing> outgoing(const files::Operation& operation) override;

private:
    files::ParcelOut::Lock lockFor(const std::string& command, const std::string& list); // any thread
    void again();
    void keep() const;
    void makeSpares();
    void load();

    io::Scheduler& m_scheduler;
    MachineFiles& m_files;
    Host m_host;
    io::Timer m_timer;
    mutable std::mutex m_lock;
    fleet::FileJobBook m_jobs;
};

} // namespace updraft::agent
