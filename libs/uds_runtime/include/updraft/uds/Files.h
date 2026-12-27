// +--------------------------------------------------------------------------------------------------+
// | File:        Files.h                                                                             |
// | Description: Filesystem steps shared by ops and undo actions.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <cstdint>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::uds
{

// Filesystem steps shared by ops and undo actions. Paths are UTF-8; `mode` is a POSIX permission set (0755).
// Nothing throws: failures return false with a reason in *err.
// In an administrator's process every change goes through Place (src/Place.h), so a link that somebody else planted
// leads nowhere.
class UPDRAFT_UDS_RUNTIME_EXPORT Files
{
public:
    // What QFileInfo reported: isLink does not follow a link, isDir and exists do (a dangling link is missing).
    static bool isLink(const std::string& path);
    static bool isDir(const std::string& path);
    static bool isFile(const std::string& path);
    static bool exists(const std::string& path);
    static std::string folderOf(const std::string& path); // the folder part ("." when there is none, "/" for "/x")
    static std::string fileName(const std::string& path); // after the last '/'
    static int modeOf(const std::string& path);           // of what a link points to; -1 if missing
    static bool setMode(const std::string& path, int mode);
    static bool isInside(const std::string& child, const std::string& root); // canonical-prefix check
    static bool existsAny(const std::string& path);                          // file, dir or (dangling) symlink
    static std::vector<std::string>
    missingDirs(const std::string& dir);          // non-existing ancestors, top-down, including `dir`
    static bool makePath(const std::string& dir); // with its parents; true when it is there
    static bool removeEmptyDir(const std::string& dir);
    static bool rename(const std::string& from,
                       const std::string& to); // never replaces what is at `to` (a dangling link does not count)
    static std::vector<std::string> list(const std::string& dir, bool* ok);
    static bool guarded(); // whether this process has to mind other people's links
    static bool ensureParent(const std::string& path, std::string* err);

    static bool moveTree(const std::string& from, const std::string& to,
                         std::string* err); // rename, else copy + remove
    static bool copyTree(const std::string& from, const std::string& to, std::string* err); // keeps permissions
    static bool removeTree(const std::string& path, std::string* err);
    // Flush a file (and its directory entry) to stable storage. Journal backups use this so a power cut between "backup
    // written" and "original overwritten" cannot leave the only copy of the old bytes in the page cache.
    static bool syncFile(const std::string& path, std::string* err);
    static bool copyFileDurable(const std::string& from, const std::string& to,
                                std::string* err); // copyFile + syncFile
    static bool copyFile(const std::string& from, const std::string& to,
                         std::string* err);                // overwrites, keeps permissions
    static bool removeFileOrLink(const std::string& path); // regular file or symlink only

    // Streams src into dest through an atomic replace while hashing; commits only if the digest matches
    // `expectedSha256` (lower-case hex, when non-empty). `mode` < 0: the source's permissions plus owner write.
    // `onChunk` is told the size of every chunk written (1 MiB at most), for progress.
    static bool installFile(const std::string& src, const std::string& dest, const std::string& expectedSha256,
                            int mode, std::string* err, const std::function<void(std::int64_t)>& onChunk = {});
    // Ask the OS to delete `path` at the next restart (Windows MoveFileEx; elsewhere false: nothing to schedule).
    static bool deleteAtReboot(const std::string& path);
    // Windows: whether all that is left in a folder, at any depth, is files moved aside while in use. False elsewhere,
    // where files in use can be deleted and nothing waits for a restart.
    static bool onlyParkedFiles(const std::string& dir);

    static std::string readLink(const std::string& path); // raw link text ("" if not a link)
    static bool makeSymlink(const std::string& target, const std::string& linkPath, std::string* err);
    // Atomic replace; a symlink at `path` is written through to its target. keepMode >= 0 is applied afterwards,
    // else an existing file keeps its permissions and a new one gets 0666 less the umask.
    static bool writeFile(const std::string& path, std::string_view data, int keepMode, std::string* err);

    // Who a file belongs to and who may do what with it. A file that is put in another's place has to be given them.
    struct Rights
    {
        int mode = -1; // POSIX; -1 = 0644
                       // POSIX; -1 = this process's
        std::int64_t owner = -1;
        std::int64_t group = -1;
        std::string label; // Linux: the SELinux context; Windows: owner and access list, as SDDL
    };

    static bool rightsOf(const std::string& path, Rights* out,
                         std::string* err); // of a file, never of what a link points to
    static bool replaceFile(const std::string& path, std::string_view data, const Rights& rights,
                            std::string* err); // atomic; the folder has to be there
    static bool readFileLimited(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err);
    // For what an administrator's process acts on later (the record of an installation): in such a process it is
    // refused unless root owns it and its folder and nobody else may write there.
    static bool readRootOwned(const std::string& path, std::int64_t maxBytes, std::string* out, std::string* err);
    static bool copyRootOwned(const std::string& from, const std::string& to, std::string* err);
    // A folder for that: one that somebody else put there under the name is thrown away first.
    static bool makeRootOwnedDir(const std::string& dir, std::string* err);
    static void guardForTests(bool on); // as if this process were root and its user somebody else

private:
    static bool fail(std::string* err, const std::string& why);
    static std::string absoluteFolderOf(const std::string& path);
    static std::string canonical(const std::string& p);

    static bool renameOver(const std::string& from, const std::string& to, std::string* err);
#ifndef _WIN32
    static void emptyAndRemove(const std::string& path);
#endif
    class Source;
    static std::string doubtAbout(const Source& in, const std::string& path);
    static bool read(const std::string& path, std::int64_t maxBytes, bool rootOwned, std::string* out,
                     std::string* err);
    static bool copy(const std::string& from, const std::string& to, bool rootOwned, std::string* err);
};

} // namespace updraft::uds
