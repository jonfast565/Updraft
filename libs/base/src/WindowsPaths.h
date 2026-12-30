// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsPaths.h                                                                      |
// | Description: Paths of Windows, from 3.1 on: C:\Folder\a.txt, \\server\share\a.txt.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/PathBuilder.h"

namespace updraft::base
{

// Paths of Windows, from 3.1 on: C:\Folder\a.txt, \\server\share\a.txt.
class WindowsPaths : public PathBuilder
{
public:
    PathStyle style() const override { return PathStyle::Windows; }

    std::string_view name() const override { return "windows"; }

    char separator() const override { return '\\'; }

    std::string folderOf(std::string_view path) const override;
    bool absolute(std::string_view path) const override;
    std::string problemOf(std::string_view name) const override;
    std::string fromScript(std::string_view path) const override;
    std::string toScript(std::string_view path) const override;

    bool isTop(std::string_view part) const override { return part.size() == 2 && part[1] == ':'; }

    std::string_view topNeeded() const override { return "a drive, such as file:///D:/updates"; }

    bool hasServers() const override { return true; }

    // "CON" and the like name a device in every folder, and would hang Windows 95.
    static bool deviceName(std::string_view name);
};

} // namespace updraft::base
