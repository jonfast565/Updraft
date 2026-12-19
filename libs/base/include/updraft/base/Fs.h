#pragma once
#include "updraft/base/Export.h"

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::base {

// Filesystem helpers on std::filesystem. Paths are UTF-8. Nothing throws; failures return false/nullopt with a reason.
class UPDRAFT_BASE_EXPORT Fs {
public:
    // Something is at `path`, including a dangling symlink.
    static bool existsAny(const std::string &path);
    // Whole file, at most `maxBytes`.
    static std::optional<std::string> readFile(const std::string &path, std::size_t maxBytes, std::string *err = nullptr);
    // Writes a sibling temp file, fsyncs it and renames it over `path`, so readers see the old or the new content.
    // The new file keeps the old one's permissions (0600 when there was none).
    static bool writeFileAtomic(const std::string &path, std::string_view data, std::string *err = nullptr);
    // Who may read a file written atomically: a replaced file keeps its permissions unless it must be Private.
    enum class Access {
        KeepOrPrivate,   // a new file is 0600 (the default above)
        KeepOrShared,    // a new file is 0666 less the umask, like any program's output (manifests, policies, public keys)
        Private,         // always 0600 (secret keys)
    };
    static bool writeFileAtomic(const std::string &path, std::string_view data, Access access, std::string *err = nullptr);
    static bool makeDirs(const std::string &dir, std::string *err = nullptr);
    // UTF-8 text <-> std::filesystem::path, the same on every platform (a plain std::string is the ANSI code page on Windows).
    static std::filesystem::path path(const std::string &utf8);
    static std::string utf8(const std::filesystem::path &p);
};

// A new, empty, owner-only folder under the system temp folder, removed with everything in it when this goes away.
class UPDRAFT_BASE_EXPORT ScratchDir {
public:
    ScratchDir();
    ~ScratchDir();
    ScratchDir(const ScratchDir &) = delete;
    ScratchDir &operator=(const ScratchDir &) = delete;

    bool isValid() const { return !m_path.empty(); }
    const std::string &path() const { return m_path; }   // empty when it could not be made

private:
    std::string m_path;
};

} // namespace updraft::base
