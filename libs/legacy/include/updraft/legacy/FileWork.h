// +--------------------------------------------------------------------------------------------------+
// | File:        FileWork.h                                                                          |
// | Description: The file operations of an old computer.                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/FileTurn.h"
#include "updraft/files/OperationDesk.h"
#include "updraft/files/Reach.h"
#include "updraft/legacy/Config.h"
#include "updraft/legacy/Export.h"
#include "updraft/legacy/FileLine.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/KeptFile.h"
#include "updraft/legacy/OldDisk.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The file operations of an old computer. It has one thread, so they follow each other, in small steps that whoever
// uses this asks for. They are kept in the client's folder and go on after a restart.
class UPDRAFT_LEGACY_EXPORT FileWork : public files::OperationDesk
{
public:
    enum class Did
    {
        Nothing, // there is nothing to do
        Waited,  // for the other side
        Worked
    };

    using Allowed = std::function<bool(const files::Operation&)>;

    FileWork(Host& host, DiskCalls& calls, const Config::Files& config, std::string folder); // `folder`: the client's

    std::uint64_t add(files::Operation op) override;
    bool pause(std::uint64_t number) override;
    bool resume(std::uint64_t number) override;
    bool remove(std::uint64_t number) override;
    void back(const std::string& account) override;
    std::vector<files::FileBook::Row> rows(std::uint64_t since = 0) const override;

    std::uint64_t revision() const override { return m_book.revision(); }

    void trim(const Allowed& allowed); // what somebody asked for who may not any more goes
    // Who carries the files of a session, and of commands; null: nobody is there.
    void carry(const std::string& account, std::shared_ptr<files::Courier> courier);
    void carryJobs(std::shared_ptr<files::Courier> courier);

    void opened(const std::string& by); // whose session it is, for the window; "": nobody's

    bool endAsked() const { return m_endAsked; } // somebody here ended it

    Did step();  // does a little, and what the window asked for
    void show(); // to the window, now
    void rest(); // nothing runs for a while: what did waits again, and all of it is on the disk

    const OldDisk& disk() const { return m_disk; }

    const files::Reach& reach() const { return m_reach; }

private:
    static constexpr std::int64_t kKeep = 30; // seconds between two records of how far something is

    static std::vector<std::string> spelled(const OldDisk& disk, const std::vector<std::string>& folders);
    std::shared_ptr<files::Courier> courierFor(const files::Operation& op) const;
    void heed();
    void changed(); // somebody asked for something, or something ended
    void bar();
    void keep();

    std::string fileOf(const char* name) const { return m_host.paths().join(m_folder, name); }

    Host& m_host;
    const Config::Files& m_config;
    std::string m_folder;
    KeptFile m_kept;
    OldDisk m_disk;
    files::Reach m_reach;
    files::FileBook m_book;
    std::shared_ptr<files::Courier> m_courier;
    std::shared_ptr<files::Courier> m_jobs;
    std::string m_account; // whose session it is
    std::unique_ptr<files::FileTurn> m_turn;
    std::string m_by;
    bool m_endAsked = false;
    bool m_runs = false;
    std::uint64_t m_running = 0;
    std::int64_t m_keptAt = 0;
    std::int64_t m_shownAt = -1;
    std::int64_t m_heededAt = -1;
};

} // namespace updraft::legacy
