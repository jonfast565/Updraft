// +--------------------------------------------------------------------------------------------------+
// | File:        DeleteTask.h                                                                        |
// | Description: Deletes for good: first it looks at all there is, so that nothing goes when         |
// |              something in it must stay, then it takes away what is in a folder before the        |
// |              folder.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../TreeWalk.h"
#include "updraft/files/Task.h"

namespace updraft::files
{

// Deletes for good: first it looks at all there is, so that nothing goes when something in it must stay, then it takes
// away what is in a folder before the folder.
class DeleteTask : public Task
{
public:
    DeleteTask(Around around, Operation operation);

    Turn step() override;

private:
    static constexpr std::size_t kMost = 1'000'000;
    static constexpr int kAtOnce = 32;

    TreeWalk m_walk;
};

} // namespace updraft::files
