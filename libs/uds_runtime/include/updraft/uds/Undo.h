// +--------------------------------------------------------------------------------------------------+
// | File:        Undo.h                                                                              |
// | Description: Undo actions are small JSON objects so the journal can be persisted and replayed    |
// |              after a crash.                                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include "updraft/base/Json.h"

#include <functional>
#include <string>

namespace updraft::uds
{

// Undo actions are small JSON objects so the journal can be persisted and replayed after a crash.
// Every action is idempotent: applying it twice, or applying it when the forward step never ran,
// leaves the same state.
//   remove_file  {path}             remove a regular file or symlink if present
//   remove_dir   {path}             rmdir if empty (non-empty = user content, left alone)
//   restore_file {path,backup,mode} copy backup over path; a missing backup is an error (data lost); set mode if >= 0
//   restore_move {from,to}          move `from` back to `to` (when `from` exists), replacing whatever is at `to`;
//                                   if neither exists the data is lost: error
//   chmod        {path,mode}
//   restore_symlink {path,target}   recreate a symlink if nothing is there
//   make_dir     {path,mode}        recreate a directory if missing
//
// Command pattern: an action is data ({"k": kind, ...}) executed by the handler registered for its kind. New op
// families register their own kinds without touching this file (Open/Closed).
class UPDRAFT_UDS_RUNTIME_EXPORT Undo
{
public:
    using Action = base::Json;
    using List = base::Json::Array;
    using Handler = std::function<std::string(const Action&)>; // "" on success, else why it failed

    static Action removeFile(const std::string& path);
    static Action removeDir(const std::string& path);
    static Action restoreFile(const std::string& path, const std::string& backup, int mode);
    static Action restoreMove(const std::string& from, const std::string& to);
    static Action chmod(const std::string& path, int mode);
    static Action restoreSymlink(const std::string& path, const std::string& target);
    static Action makeDir(const std::string& path, int mode);

    static void registerKind(const std::string& kind, Handler handler);
    // "" on success, else why it failed.
    static std::string apply(const Action& action);
};

} // namespace updraft::uds
