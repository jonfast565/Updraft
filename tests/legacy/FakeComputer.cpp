#include "FakeComputer.h"

#include "PowerCut.h"

#include <cerrno>
#include <cstdio>
#include <filesystem>
#include <map>
#include <system_error>
#ifndef _WIN32
#include <unistd.h>
#endif

using namespace updraft;

void FakeComputer::change()
{
    if (changesLeft == 0)
    {
        throw PowerCut{};
    }

    if (changesLeft > 0)
    {
        --changesLeft;
    }
}

FakeComputer::Kind FakeComputer::kind(const std::string& p) const
{
    std::error_code ec;
    const auto result = std::filesystem::symlink_status(p, ec);

    return std::filesystem::is_symlink(result)     ? Kind::Link
           : std::filesystem::is_directory(result) ? Kind::Folder
           : std::filesystem::exists(result)       ? Kind::File
                                                   : Kind::None;
}

std::optional<std::vector<std::string>> FakeComputer::list(const std::string& p) const
{
    std::vector<std::string> out;

    if (!unlisted.empty() && p == unlisted)
    {
        return out;
    }

    for (const auto& e : std::filesystem::directory_iterator(p))
    {
        out.push_back(e.path().filename().string());
    }

    return out;
}

std::map<std::string, std::string> FakeComputer::places(bool) const
{
    return
    {
        { "PROGRAMFILES", root + "/programs" },
        { "APPDIR", root + "/programs" },
        { "SMPROGRAMS", root + "/menu" },
        { "TEMP", root + "/temp" }
    };
}
