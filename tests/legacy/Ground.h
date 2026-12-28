// +--------------------------------------------------------------------------------------------------+
// | File:        Ground.h                                                                            |
// | Description: The bare file system of an old Mac, with links told apart and no shortcuts.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Computer.h"
#include "updraft/legacy/Shortcut.h"

#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace updraft::test
{

class Ground : public legacy::Computer
{
public:
    Kind kind(const std::string& p) const override
    {
        std::error_code ec;
        const auto result = std::filesystem::symlink_status(p, ec);

        return std::filesystem::is_symlink(result)     ? Kind::Link
               : std::filesystem::is_directory(result) ? Kind::Folder
               : std::filesystem::exists(result)       ? Kind::File
                                                       : Kind::None;
    }

    bool removeFolder(const std::string&) override { return false; }

    std::optional<std::vector<std::string>> list(const std::string&) const override { return std::nullopt; }

    std::map<std::string, std::string> places(bool) const override { return {}; }

    std::string systemVersion() const override { return "10.4"; }

    bool administrator() const override { return admin; }

    std::string makeShortcut(const legacy::Shortcut&) override { return "no"; }

    bool admin = true;
};

} // namespace updraft::test
