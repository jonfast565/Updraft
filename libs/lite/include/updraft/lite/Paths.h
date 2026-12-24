#pragma once
#include "updraft/lite/Export.h"

#include <optional>
#include <string>
#include <string_view>

namespace updraft::lite {

// Paths as each old system writes them. std::filesystem is not used: Windows 95 and Mac OS 9 cannot run it.
class UPDRAFT_LITE_EXPORT Paths {
public:
    enum class Style { Posix, Windows, Classic };   // /a/b, C:\a\b, Disk:a:b

    explicit Paths(Style style) : m_style(style) {}
    Style style() const { return m_style; }

    std::string join(std::string_view folder, std::string_view name) const;
    std::string name(std::string_view path) const { return std::string(path.substr(path.rfind(separator()) + 1)); }   // the last part

    // The folder a file: URL names: file:///D:/updates, file://server/share (Windows), file:///Macintosh%20HD/Updates
    // (Classic). nullopt with *why when it names none.
    std::optional<std::string> fromFileUrl(std::string_view url, std::string *why) const;

    // Names a place whatever folder is the current one: /a/b, C:\a, Disk:a. Never one with a way up in it.
    bool absolute(std::string_view path) const;

    // One file or folder name that means the same on all of them: printable ASCII, no separator or wildcard, not a DOS
    // device ("CON" would hang Windows 95), no dot or space at the end.
    static bool validName(std::string_view name);
    static std::string extension(std::string_view name);   // lower case with its dot, "" when there is none

private:
    static bool deviceName(std::string_view name);
    char separator() const;
    Style m_style;
};

} // namespace updraft::lite
