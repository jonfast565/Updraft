// +--------------------------------------------------------------------------------------------------+
// | File:        Transfers.h                                                                         |
// | Description: This computer's half of the files that go to a machine or come from it: what the    |
// |              machine gets is given here, and the other way round.                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/file_session/Export.h"
#include "updraft/files/Disk.h"
#include "updraft/files/FileQueue.h"
#include "updraft/files/Listed.h"
#include "updraft/files/Reach.h"

#include <cstdint>
#include <functional>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace updraft::file_session
{

// This computer's half of the files that go to a machine or come from it: what the machine gets is given here, and the
// other way round. It is kept on the disk, so that the next session goes on with what this one didn't finish.
class UPDRAFT_FILE_SESSION_EXPORT Transfers
{
public:
    struct Options
    {
        std::string store; // one file for each machine, "" = nowhere
        std::uint64_t most = 0;
        std::function<void()> changed;
    };

    explicit Transfers(Options options);

    void join(std::shared_ptr<files::Courier> courier); // a session is there, or null: none

    void wake() { m_queue->wake(); }

    // The machine has given it this number. `mine`: files of this computer, or the folder for what comes.
    void begin(std::uint64_t number, const files::Operation& asked, const std::vector<std::string>& mine);

    // What the machine says of its operations; gives those that this computer knows nothing of, those that wait for it
    // although it is there, and how those ended here that still go on there.
    struct Unsettled
    {
        std::vector<std::uint64_t> unknown;
        std::vector<std::uint64_t> waiting;
        std::vector<std::pair<std::uint64_t, std::string>> over;
    };

    Unsettled told(const std::vector<files::Listed>& rows, bool all);

    // Of an operation of the machine: what went wrong here ("" = nothing), and where the files are.
    std::string problem(std::uint64_t number) const;
    std::vector<std::string> places(std::uint64_t number) const;

    files::Disk& disk() { return *m_disk; }

private:
    static std::string name(const files::Operation& op);

    std::shared_ptr<files::Courier> courier() const;
    std::optional<files::FileBook::Row> find(std::uint64_t number) const;

    std::unique_ptr<files::Disk> m_disk;
    files::Reach m_reach;
    std::uint64_t m_most;
    mutable std::mutex m_lock;
    std::shared_ptr<files::Courier> m_courier;
    std::unique_ptr<files::FileQueue> m_queue; // the last: its threads use the others
};

} // namespace updraft::file_session
