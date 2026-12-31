// +--------------------------------------------------------------------------------------------------+
// | File:        Fs.h                                                                                |
// | Description: Filesystem helpers on std::filesystem.                                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Export.h"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::base
{

// Filesystem helpers on std::filesystem. Paths are UTF-8. Nothing throws; failures return false/nullopt with a reason.
class UPDRAFT_BASE_EXPORT Fs
{
public:
    // Something is at `path`, including a dangling symlink.
    static bool existsAny(const std::string& path);
    // Whole file, at most `maxBytes`.
    static std::optional<std::string> readFile(const std::string& path, std::size_t maxBytes,
                                               std::string* err = nullptr);
    // The same of a file somebody else may have put there: a pipe or a device in its place is refused instead of waited
    // for.
    static std::optional<std::string> readRegular(const std::string& path, std::size_t maxBytes,
                                                  std::string* err = nullptr);
    // At most the first `n` bytes of a file, however large it is.
    static std::optional<std::string> readPrefix(const std::string& path, std::size_t n);
    // Writes a sibling temp file, fsyncs it and renames it over `path`, so readers see the old or the new content.
    // The new file keeps the old one's permissions (0600 when there was none).
    static bool writeFileAtomic(const std::string& path, std::string_view data, std::string* err = nullptr);
    // Who may read a file written atomically: a replaced file keeps its permissions unless it must be Private.
    enum class Access
    {
        KeepOrPrivate, // a new file is 0600 (the default above)
        KeepOrShared, // a new file is 0666 less the umask, like any program's output (manifests, policies, public keys)
        Private,      // always 0600 (secret keys)
    };
    static bool writeFileAtomic(const std::string& path, std::string_view data, Access access,
                                std::string* err = nullptr);
    static bool makeDirs(const std::string& dir, std::string* err = nullptr);
    // A file or symbolic link (never a folder); true when nothing is left at `path`.
    static bool remove(const std::string& path);
    // `path` and everything under it; true when nothing is left.
    static bool removeTree(const std::string& path);
    // Bytes free to this user where `dir` is, or at its nearest existing ancestor (an install folder usually does not
    // exist yet); "" is the current drive's root. -1 when it cannot be told.
    static std::int64_t freeBytes(const std::string& dir);
    static std::filesystem::path existingParent(const std::string& dir); // dir or its nearest existing parent
    // UTF-8 text <-> std::filesystem::path, the same on every platform (a plain std::string is the ANSI code page on
    // Windows).
    static std::filesystem::path path(const std::string& utf8);
    static std::string utf8(const std::filesystem::path& p);
    // A path that starts at a root, not at the current folder: "/x" everywhere, and on Windows also "C:/x" and
    // "//server/share" ("/x" is then on the current drive). What a setting that must not be relative is checked with.
    static bool isAbsolute(const std::string& path);
    // Whether the owner may run this file: its owner execute bit; on Windows, which has none (every file reports it), a
    // fixed set of program extensions, so a package built there marks programs alone as executable.
    static bool ownerCanExecute(const std::filesystem::path& p, const std::filesystem::file_status& st);
    // QDir::cleanPath's rules: '/' separators (Windows: '\\' too), no empty or "." segments, ".." folded where it can
    // be (one that cannot be, as in "/.." or "../a", stays), no trailing '/' except the root; "" stays "". Unlike Qt,
    // the result is always clean ("/.///x" is "/x"; Qt gave "//x").
    static std::string cleanPath(std::string_view path);
    // The same, and nothing is above the root: "/../x" is "/x".
    static std::string cleanFromRoot(std::string_view path);
    // The folder part of a name with '/': "." when there is none, "/" for "/x".
    static std::string folderOf(const std::string& path);
    // A relative path taken from the current folder, then cleaned (QFileInfo::absoluteFilePath, always cleaned).
    static std::string absolutePath(std::string_view path);

    static bool fail(std::string* err, std::string why); // false, with the reason in `err` when there is one

private:
    static std::filesystem::path utf8Path(const std::string& p);
    static std::string rootOf(const std::string& text, bool isUnc, std::size_t* start);
    static std::vector<std::string> cleanSegments(const std::string& text, std::size_t start);
};

} // namespace updraft::base
