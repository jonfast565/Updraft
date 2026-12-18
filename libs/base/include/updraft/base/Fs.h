#pragma once
#include "updraft/base/Export.h"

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
    static bool makeDirs(const std::string &dir, std::string *err = nullptr);
};

} // namespace updraft::base
