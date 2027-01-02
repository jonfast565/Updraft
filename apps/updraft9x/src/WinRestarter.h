// +--------------------------------------------------------------------------------------------------+
// | File:        WinRestarter.h                                                                      |
// | Description: Windows 3.1 to Me: every program is asked to quit, and one that refuses holds it    |
// |              up.                                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Restarter.h"

#include <string>
#include <windows.h>

namespace updraft::win9x
{

// Windows 3.1 to Me: every program is asked to quit, and one that refuses holds it up.
// From Windows 95 on the keeper does it (keeper/Restarting), once this program is gone.
class WinRestarter : public legacy::Restarter
{
public:
    explicit WinRestarter(std::string folder);

    std::string restart() override;

private:
    HWND keeper() const;

    std::string m_folder;
};

} // namespace updraft::win9x
