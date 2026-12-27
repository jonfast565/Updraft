// +--------------------------------------------------------------------------------------------------+
// | File:        MacFolders.h                                                                        |
// | Description: On a classic Mac, the directory number of a volume's top folder.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <cstring>
#include <Gestalt.h>

namespace updraft::macos9
{

class MacFolders
{
public:
    static constexpr long kTopFolder = 2;
};

} // namespace updraft::macos9
