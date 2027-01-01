// +--------------------------------------------------------------------------------------------------+
// | File:        DiskNames.h                                                                         |
// | Description: Paths and names as the fleet writes them ("/Macintosh HD/Letters/a.txt",            |
// |              "C:/a.txt", "/ADFS::HardDisc4.$/a.txt", in UTF-8) and as an old system does, in its |
// |              own characters.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Paths.h"
#include "updraft/stuffit/Charset.h"

#include <string>
#include <string_view>

namespace updraft::legacy
{

// Paths and names as the fleet writes them ("/Macintosh HD/Letters/a.txt", "C:/a.txt", "/ADFS::HardDisc4.$/a.txt", in
// UTF-8) and as an old system does, in its own characters.
class UPDRAFT_LEGACY_EXPORT DiskNames
{
public:
    DiskNames(Paths::Style style, Charset::Name charset)
        : m_style(style),
          m_charset(charset)
    {}

    std::string native(std::string_view path) const;     // "" when it has a name this system has no characters for
    std::string nativeName(std::string_view name) const; // as it is in a path; "" as well
    std::string name(std::string_view native) const;     // of one in a folder
    std::string top(std::string_view native) const;      // the path of a disk
    std::string path(std::string_view native) const;     // of anything
    bool survives(std::string_view native) const;        // whether name() leads back to it
    bool possible(std::string_view name, bool shortOnly) const; // a file can be called so here

private:
    std::string encoded(std::string_view text) const; // "" when something has no character
    std::string decoded(std::string_view native) const;
    static bool isShort(std::string_view name); // "README.TXT"

    Paths::Style m_style;
    Charset::Name m_charset;
};

} // namespace updraft::legacy
