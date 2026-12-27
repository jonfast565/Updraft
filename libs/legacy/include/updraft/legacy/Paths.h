// +--------------------------------------------------------------------------------------------------+
// | File:        Paths.h                                                                             |
// | Description: Paths as each old system writes them. std::filesystem is not used: Windows 95 and   |
// |              Mac OS 9 cannot run it.                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// Paths as each old system writes them. std::filesystem is not used: Windows 95 and Mac OS 9 cannot run it.
class UPDRAFT_LEGACY_EXPORT Paths
{
public:
    enum class Style
    {
        Posix,
        Windows,
        Classic
    }; // /a/b, C:\a\b, Disk:a:b

    explicit Paths(Style style)
        : m_style(style)
    {}

    Style style() const { return m_style; }

    std::string join(std::string_view folder, std::string_view name) const;

    std::string name(std::string_view path) const
    {
        return std::string(path.substr(path.rfind(separator()) + 1));
    } // the last part

    // The folder a file: URL names: file:///D:/updates, file://server/share (Windows), file:///Macintosh%20HD/Updates
    // (Classic). nullopt with *why when it names none.
    std::optional<std::string> fromFileUrl(std::string_view url, std::string* why) const;

    // Names a place whatever folder is the current one: /a/b, C:\a, Disk:a. Never one with a way up in it.
    bool absolute(std::string_view path) const;

    // One file or folder name that means the same on all of them: printable ASCII, no separator or wildcard, not a DOS
    // device ("CON" would hang Windows 95), no dot or space at the end.
    static bool validName(std::string_view name);
    static std::string extension(std::string_view name); // lower case with its dot, "" when there is none

    // A full path whose last part may have * and ? in it: files to collect. Plain ASCII, except where files have UTF-8
    // names.
    bool pattern(std::string_view path) const;
    bool matches(std::string_view pattern,
                 std::string_view name) const;         // without a difference of case, as these systems do it
    std::string folderOf(std::string_view path) const; // "C:\\" for "C:\\a.log"
    std::string nameOf(std::string_view path) const;
    bool within(std::string_view folder, std::string_view other) const; // it is `other`, or below it

private:
    static bool deviceName(std::string_view name);
    char separator() const;
    Style m_style;
};

} // namespace updraft::legacy
