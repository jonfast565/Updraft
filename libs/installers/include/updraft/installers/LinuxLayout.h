// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxLayout.h                                                                       |
// | Description: Puts a layout where Linux expects things: the files into their folder, an entry in  |
// |              the applications menu or a link in usr/bin.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/installers/Layout.h"
#include "updraft/installers/LinuxContents.h"

#include <string>

namespace updraft::installers
{

// Puts a layout where Linux expects things: the files into their folder, an entry in the applications menu or a link in
// /usr/bin.
class UPDRAFT_INSTALLERS_EXPORT LinuxLayout
{
public:
    enum class Kind
    {
        Deb,
        Rpm
    };

    static LinuxContents of(const Layout& layout, Kind kind);

private:
    static std::string arch(const std::string& platform, Kind kind);
    static std::string menuEntry(const Layout& layout, const std::string& program);
    static std::string command(const std::string& program); // as Exec= wants it
    static std::string value(const std::string& text);      // of a key in a menu entry
};

} // namespace updraft::installers
