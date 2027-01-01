// +--------------------------------------------------------------------------------------------------+
// | File:        FileTurn.h                                                                          |
// | Description: Takes an operation out of the book and does it.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/files/Export.h"
#include "updraft/files/FileBook.h"
#include "updraft/files/Task.h"

#include <functional>
#include <memory>

namespace updraft::files
{

// Takes an operation out of the book and does it. With threads each has one, and the book is locked for pick() and
// settle(), never for work(); without, the three follow each other whenever there is time.
class UPDRAFT_FILES_EXPORT FileTurn
{
public:
    using Surroundings = std::function<Task::Around(const Operation&)>;

    explicit FileTurn(Surroundings around);

    bool pick(FileBook* book, bool smallOnly); // false: there is nothing to do now
    void work();                               // one step
    bool settle(FileBook* book);               // whether it goes on

    bool idle() const { return m_turn == Task::Turn::Later; } // the last step found nothing to do

private:
    Surroundings m_around;
    std::unique_ptr<Task> m_task;
    Operation m_op;
    FileBook::Wanted m_wanted = FileBook::Wanted::Go;
    Task::Turn m_turn = Task::Turn::More;
    bool m_again = false;
    bool m_dropped = false;
};

} // namespace updraft::files
