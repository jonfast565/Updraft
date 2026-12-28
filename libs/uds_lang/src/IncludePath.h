// +--------------------------------------------------------------------------------------------------+
// | File:        IncludePath.h                                                                       |
// | Description: Include paths as QDir/QFileInfo treated them: '/' separated, cleaned, canonical     |
// |              when they exist.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"

#include <filesystem>

namespace updraft::uds
{

// Include paths as QDir/QFileInfo treated them: '/' separated, cleaned, canonical when they exist.
class IncludePath
{
public:
    // QFileInfo::path(): the folder part, "." when there is none.
    static std::string folderOf(const std::string& file);

    static bool isAbsolute(const std::string& p);

    // QDir::cleanPath: no empty or "." parts, ".." folded into its parent where there is one, no trailing '/'.
    static std::string clean(const std::string& path);

    static std::string canonical(const std::string& path)
    {
        std::error_code ec;
        const auto currentCanonical = std::filesystem::canonical(base::Fs::path(path), ec);

        return ec ? std::string() : base::Fs::utf8(currentCanonical.generic_u8string()); // '/' on Windows too
    }
};

} // namespace updraft::uds
