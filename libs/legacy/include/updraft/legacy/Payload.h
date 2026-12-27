// +--------------------------------------------------------------------------------------------------+
// | File:        Payload.h                                                                           |
// | Description: What lies at the top of an unpacked archive or a disk image, and which one of it is |
// |              installed: the one package, else the one application, else the one folder with an   |
// |              application in it.                                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// What lies at the top of an unpacked archive or a disk image, and which one of it is installed: the one package, else
// the one application, else the one folder with an application in it. Anything less clear is refused: nobody is there
// to be asked.
struct UPDRAFT_LEGACY_EXPORT Payload
{
    enum class Kind
    {
        Application,
        Package,
        Folder,
        Other
    }; // Folder: with an application right in it

    struct Item
    {
        std::string name;
        Kind kind = Kind::Other;
    };

    static const Item* pick(const std::vector<Item>& items, std::string* why); // null with the reason
};

} // namespace updraft::legacy
