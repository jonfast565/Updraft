// +--------------------------------------------------------------------------------------------------+
// | File:        KindTable.h                                                                         |
// | Description: The undo handler for each kind of journal entry, shared by the process behind a     |
// |              lock.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "FileUndo.h"
#include "updraft/uds/Undo.h"

#include <map>
#include <mutex>

namespace updraft::uds
{

struct KindTable
{
    std::mutex lock;
    std::map<std::string, Undo::Handler> handlers =
    {
        {
            "remove_file",
            FileUndo::removeFile
        },
        {
            "remove_dir",
            FileUndo::removeDir
        },
        {
            "restore_file",
            FileUndo::restoreFile
        },
        {
            "restore_move",
            FileUndo::restoreMove
        },
        {
            "chmod",
            FileUndo::chmod
        },
        {
            "restore_symlink",
            FileUndo::restoreSymlink
        },
        {
            "make_dir",
            FileUndo::makeDir
        },
    };

    static KindTable& get()
    {
        static KindTable table;

        return table;
    }
};

} // namespace updraft::uds
