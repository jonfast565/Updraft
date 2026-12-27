// +--------------------------------------------------------------------------------------------------+
// | File:        NtRights.h                                                                          |
// | Description: Who may use a file on Windows NT, as the bytes of a self-relative security          |
// |              descriptor.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/model/SystemItem.h"

#include <cstdint>
#include <string>
#include <string_view>

namespace updraft::legacy
{

// Who may use a file on Windows NT, as the bytes of a self-relative security descriptor. Made and read here, because NT
// 3.1 to 4 have no functions for it, and so that it is tried without a Windows.
class UPDRAFT_LEGACY_EXPORT NtRights
{
public:
    using Readers = SystemItem::Readers;
    // For SYSTEM and administrators, and for Everyone also to be read by users. `shut`: nothing from the folder is
    // added (Windows 2000 on).
    static std::string make(Readers who, bool shut);
    static bool fits(Readers who, std::string_view descriptor); // what can't be read fits nobody
    static bool hasOwner(std::string_view descriptor);
};

} // namespace updraft::legacy
