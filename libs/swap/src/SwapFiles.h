// +--------------------------------------------------------------------------------------------------+
// | File:        SwapFiles.h                                                                         |
// | Description: Tells whether a file of an agent self-update exists, without throwing.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"

#include <filesystem>

namespace updraft::selfswap
{

namespace fs = std::filesystem;

class SwapFiles
{
public:
    static bool exists(const std::string& p)
    {
        std::error_code ec;

        return fs::exists(base::Fs::path(p), ec);
    }
};

} // namespace updraft::selfswap
