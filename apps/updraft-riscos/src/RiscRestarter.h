// +--------------------------------------------------------------------------------------------------+
// | File:        RiscRestarter.h                                                                     |
// | Description: The desktop's own shutdown, which asks every task first and then resets the         |
// |              computer.                                                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Restarter.h"

namespace updraft::riscos
{

// The desktop's own shutdown, which asks every task first and then resets the computer.
class RiscRestarter : public legacy::Restarter
{
public:
    std::string restart() override;
};

} // namespace updraft::riscos
