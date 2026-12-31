// +--------------------------------------------------------------------------------------------------+
// | File:        IncludePath.h                                                                       |
// | Description: Include paths as QDir/QFileInfo treated them: '/' separated, cleaned, canonical     |
// |              when they exist.                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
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
    static bool isAbsolute(const std::string& p);

    static std::string canonical(const std::string& path)
    {
        std::error_code ec;
        const auto currentCanonical = std::filesystem::canonical(base::Fs::path(path), ec);

        return ec ? std::string() : base::Fs::utf8(currentCanonical.generic_u8string()); // '/' on Windows too
    }
};

} // namespace updraft::uds
