// +--------------------------------------------------------------------------------------------------+
// | File:        ComputerProbe.h                                                                     |
// | Description: Asks the operating system what this computer is (ComputerDetails).                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Export.h"
#include "updraft/model/ComputerDetails.h"

namespace updraft::agent
{

// Asks the operating system what this computer is (ComputerDetails). Whatever it doesn't say stays empty.
class UPDRAFT_MACHINE_FACTS_EXPORT ComputerProbe
{
public:
    static ComputerDetails read();

private:
    static void board(ComputerDetails* d); // maker, model, serial number, processor
    static std::string signedIn();         // who sits at it: the name of the account, "" = nobody
};

} // namespace updraft::agent
