// +--------------------------------------------------------------------------------------------------+
// | File:        Path.h                                                                              |
// | Description: Joins and takes apart paths held as UTF-8 text with forward slashes.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Fs.h"

#include <cerrno>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>
#include <string_view>

namespace updraft::test
{

class Path
{
public:
    static std::filesystem::path of(std::string_view p) { return base::Fs::path(std::string(p)); }

    static std::string text(const std::filesystem::path& p)
    {
        return base::Fs::utf8(p.generic_u8string());
    } // '/' on Windows too

    static std::string join(std::string_view dir, std::string_view name)
    {
        if (dir.empty())
        {
            return std::string(name);
        }

        if (!name.empty() && (name.front() == '/' || of(name).is_absolute()))
        {
            return std::string(name); // "/x", "C:/x"
        }

        return dir.back() == '/' ? std::string(dir) + std::string(name) : std::string(dir) + "/" + std::string(name);
    }

    static std::string fileName(std::string_view p)
    {
        const auto at = p.find_last_of('/');

        return std::string(at == std::string_view::npos ? p : p.substr(at + 1));
    }

    static std::string dirOf(std::string_view p)
    {
        const auto at = p.find_last_of('/');

        if (at == std::string_view::npos)
        {
            return ".";
        }

        return at == 0 ? "/" : std::string(p.substr(0, at));
    }
};

} // namespace updraft::test
