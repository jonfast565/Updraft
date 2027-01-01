// +--------------------------------------------------------------------------------------------------+
// | File:        FileQueue.h                                                                         |
// | Description: Does the file operations of a machine, several at once, and keeps them on the disk, |
// |              so that a restart loses none.                                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/ThreadHandle.h"
#include "updraft/files/Export.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/FileTurn.h"
#include "updraft/files/OperationDesk.h"

#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace updraft::files
{

// Does the file operations of a machine, several at once, and keeps them on the disk, so that a restart loses none.
// Any thread may ask it. One more worker than `atOnce` takes only small ones: they never wait behind large ones.
class UPDRAFT_FILES_EXPORT FileQueue : public OperationDesk
{
public:
    struct Options
    {
        std::string store; // the file it is kept in, "" = nowhere
        int atOnce = 4;
        FileTurn::Surroundings around;
        std::function<void()> changed; // on a worker's thread, when one begins or ends
    };

    FileQueue(Disk& disk, Options options);
    ~FileQueue() override; // stops between two steps; what ran goes on next time
    FileQueue(const FileQueue&) = delete;
    FileQueue& operator=(const FileQueue&) = delete;

    std::uint64_t add(Operation op) override;
    bool pause(std::uint64_t number) override;
    bool resume(std::uint64_t number) override;
    bool remove(std::uint64_t number) override;
    void back(const std::string& account) override;
    void flush(); // what was asked for is on the disk when this returns; else it is a moment later
    void wake();  // something a worker waits for may be there

    std::vector<FileBook::Row> rows(std::uint64_t since = 0) const override;
    std::uint64_t revision() const override;
    bool busy() const;

    std::uint64_t began() const { return m_began; } // the revision it started with: what was there before

private:
    void work(base::ThreadHandle* self, bool smallOnly);
    bool change(const std::function<bool(FileBook&)>& how);
    void measure(Operation* op) const;
    void keep();
    void wakeAll();
    void keepUp();

    Disk& m_disk;
    Options m_options;
    mutable std::mutex m_lock;
    FileBook m_book;
    std::uint64_t m_began = 0;
    std::uint64_t m_kept = 0; // the revision that is on the disk
    std::mutex m_writing;
    std::deque<base::ThreadHandle> m_workers;
    base::ThreadHandle m_keeper; // writes, a little later, so that a hundred changes are written once
};

} // namespace updraft::files
