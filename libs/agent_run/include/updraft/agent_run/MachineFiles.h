// +--------------------------------------------------------------------------------------------------+
// | File:        MachineFiles.h                                                                      |
// | Description: The file operations of this machine, whoever asked for them, and what may be        |
// |              touched here.                                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/FilesConfig.h"
#include "updraft/agent_run/Export.h"
#include "updraft/base/Json.h"
#include "updraft/files/Disk.h"
#include "updraft/files/FileQueue.h"
#include "updraft/files/OperationDesk.h"
#include "updraft/files/Reach.h"
#include "updraft/io/Scheduler.h"
#include "updraft/io/Timer.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::agent
{

// The file operations of this machine, whoever asked for them, and what may be touched here. It outlives the sessions
// that fill it, and while something runs it says every moment how far that is. For the engine's thread, where nothing
// else is said.
class UPDRAFT_AGENT_RUN_EXPORT MachineFiles
{
public:
    static constexpr std::string_view kWork = "files:"; // before an operation's number, where work has names

    struct Options
    {
        FilesConfig config;
        std::string store;              // the file its operations are kept in
        std::vector<std::string> never; // Updraft's own, which nobody gets at
        std::string buildFolder;        // automation.build_folder: all that commands without a person reach
    };

    struct Host
    {
        std::function<void(const std::string& level, const std::string& text)> record; // the machine's history
        std::function<void()> changed;                                                 // what rows() says
        // whether the account may still ask for it; none knows when there is no trust file
        std::function<bool(const files::Operation&)> allowed;
    };

    MachineFiles(io::Scheduler& scheduler, Options options, Host host);
    ~MachineFiles(); // what runs goes on next time
    MachineFiles(const MachineFiles&) = delete;
    MachineFiles& operator=(const MachineFiles&) = delete;

    const FilesConfig& config() const { return m_opt.config; }

    const std::string& buildFolder() const { return m_opt.buildFolder; }

    const files::Disk& disk() const { return *m_disk; }

    std::shared_ptr<const files::Reach> reach() const { return m_reach; }

    files::OperationDesk& desk() { return *m_queue; }

    // Any thread. The courier of whoever is connected carries what they asked for; null: nobody is there now.
    void carry(const std::string& account, std::shared_ptr<files::Courier> courier);

    void carryJobs(std::shared_ptr<files::Courier> courier); // the same for what commands asked for

    void wake() { m_queue->wake(); }

    std::vector<files::FileBook::Row> rows() const { return m_queue->rows(); }

    bool busy() const { return m_queue->busy(); } // a restart would interrupt it

    void trustChanged(); // somebody may have been let go: what they asked for goes, too

private:
    static std::string said(const files::FileBook::Row& row);

    std::shared_ptr<files::Courier> courierFor(const files::Operation& op) const;
    void look();
    void take(const std::function<bool(const files::Operation&)>& gone, const std::string& why);

    Options m_opt;
    Host m_host;
    std::unique_ptr<files::Disk> m_disk;
    std::shared_ptr<const files::Reach> m_reach;
    mutable std::mutex m_lock;
    std::string m_account;
    std::shared_ptr<files::Courier> m_courier;
    std::shared_ptr<files::Courier> m_jobs;
    std::uint64_t m_seen = 0; // the revision up to which the history has them
    std::shared_ptr<int> m_alive = std::make_shared<int>(0);
    io::Timer m_timer;
    std::unique_ptr<files::FileQueue> m_queue; // the last: its threads use the others
};

} // namespace updraft::agent
