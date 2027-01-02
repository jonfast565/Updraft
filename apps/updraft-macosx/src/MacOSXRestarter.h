// +--------------------------------------------------------------------------------------------------+
// | File:        MacOSXRestarter.h                                                                   |
// | Description: Mac OS X's own shutdown, which only root may call.                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Restarter.h"

namespace updraft::macosx
{

// Mac OS X's own shutdown, which only root may call.
class MacOSXRestarter : public legacy::Restarter
{
public:
    bool may() const override;
    std::string restart() override;
};

} // namespace updraft::macosx
