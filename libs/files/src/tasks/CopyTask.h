// +--------------------------------------------------------------------------------------------------+
// | File:        CopyTask.h                                                                          |
// | Description: Copies or moves on this machine.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Filling.h"
#include "../TreeWalk.h"
#include "updraft/files/Task.h"

#include <memory>

namespace updraft::files
{

// Copies or moves on this machine. What stays on its volume moves by getting another name; the rest is copied, and
// what was there goes only once all of it has arrived.
class CopyTask : public Task
{
public:
    CopyTask(Around around, Operation operation, bool again);

    Turn step() override;
    void drop() override;

private:
    enum class Phase
    {
        Rename,
        Count,
        Copy,
        Clear
    };

    bool moving() const { return m_op.kind == Operation::Kind::Move; }

    Turn rename();
    Turn count();
    Turn copy();
    Turn clear();
    bool next(); // false: this one is through, for better or worse
    std::string place(const TreeWalk::Found& one, const std::string& path);
    std::string begin(const TreeWalk::Found& one, const std::string& path);
    void through(const std::string& why);

    bool m_again;
    Phase m_phase;
    TreeWalk m_walk;
    std::size_t m_at = 0;
    std::uint64_t m_read = 0;
    std::uint64_t m_before = 0; // bytes of the files that are through
    std::unique_ptr<Disk::Source> m_source;
    std::unique_ptr<Filling> m_filling;
};

} // namespace updraft::files
