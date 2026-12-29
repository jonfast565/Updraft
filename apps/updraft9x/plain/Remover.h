// +--------------------------------------------------------------------------------------------------+
// | File:        Remover.h                                                                           |
// | Description: Windows doesn't delete a program that runs, and this one is in the folder that      |
// |              goes.                                                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "WinDisk.h"

#include <string>

namespace updraft::plain_setup
{

// Windows doesn't delete a program that runs, and this one is in the folder that goes. NT moves it out of there first;
// it is deleted when the computer starts again. Never a copy among the temporary files, where others can swap it: only
// Windows 95 to Me need that, and there nothing is protected anyway.
class Remover
{
public:
    explicit Remover(WinDisk& disk);

    const std::string& folder() const { return m_folder; }

    bool moveOut();
    void moveBack();
    bool goOnAsCopy(bool silent) const;             // Windows 95
    static void waitFor(const std::string& folder); // until the first one has ended

private:
    WinDisk& m_disk;
    std::string m_self;
    std::string m_folder;
    std::string m_aside;
};

} // namespace updraft::plain_setup
