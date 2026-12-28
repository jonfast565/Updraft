// +--------------------------------------------------------------------------------------------------+
// | File:        Proc.h                                                                              |
// | Description: Linux: reads what /proc says about processes, up to a limit.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"

namespace updraft::manage
{

class Proc
{
public:
    // Files under /proc say that they are empty: read to the end, up to a limit.
    static std::string read(const std::string& file)
    {
        return base::Fs::readFile(file, 1024 * 1024).value_or(std::string());
    }

    static std::uint64_t num(std::string_view s)
    {
        std::uint64_t n = 0;

        return base::Text::toUInt64(s, &n) ? n : 0;
    }

    static std::uint32_t uid(const std::string& status);
};

} // namespace updraft::manage
