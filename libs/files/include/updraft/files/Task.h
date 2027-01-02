// +--------------------------------------------------------------------------------------------------+
// | File:        Task.h                                                                              |
// | Description: An operation being done, in small steps: between two of them it can be paused,      |
// |              stopped or left for another one.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Courier.h"
#include "updraft/files/Disk.h"
#include "updraft/files/Export.h"
#include "updraft/files/Operation.h"
#include "updraft/files/Progress.h"
#include "updraft/files/Reach.h"

#include <cstdint>
#include <memory>
#include <string>

namespace updraft::files
{

// An operation being done, in small steps: between two of them it can be paused, stopped or left for another one. So a
// computer with threads runs several beside each other, and one without takes turns.
class UPDRAFT_FILES_EXPORT Task
{
public:
    enum class Turn
    {
        More,
        Later, // it waits for the other side
        Away,  // the other side isn't there: another time
        Done   // code() says how it ended
    };

    struct Around
    {
        Disk& disk;
        const Reach& reach;
        std::shared_ptr<Courier> courier = {};
        std::uint64_t most = 0; // bytes in one operation, 0 = any
        bool foreign = false;   // what comes gets names that fit here, and a mark that says where it is from
        std::shared_ptr<const Reach> own = {}; // keeps `reach`, where this task has one of its own
    };

    virtual ~Task() = default;
    Task(const Task&) = delete;
    Task& operator=(const Task&) = delete;

    // `again`: it was begun before, and what is there of it counts.
    static std::unique_ptr<Task> make(Around around, Operation operation, bool again);

    Turn run(); // one step

    virtual void drop() {} // it is not wanted any more: nothing half done stays

    const Progress& progress() const { return m_progress; }

    const std::string& code() const { return m_code; } // "" = all of it is done

    const std::string& detail() const { return m_detail; } // which file the code is about

protected:
    virtual Turn step() = 0;

    virtual void over() {} // it ended, by itself

    Task(Around around, Operation operation)
        : m_around(std::move(around)),
          m_op(std::move(operation))
    {}

    // The first thing that goes wrong is what is told; the rest is still done where it can be.
    void failed(const std::string& code, const std::string& path);
    Turn end(const std::string& code = {}, const std::string& path = {});
    std::string noRoom(const std::string& folder, std::uint64_t bytes) const; // "", size, disk

    Around m_around;
    Operation m_op;
    Progress m_progress;

private:
    std::string m_code;
    std::string m_detail;
};

} // namespace updraft::files
