// +--------------------------------------------------------------------------------------------------+
// | File:        SystemCare.h                                                                        |
// | Description: Keeps the operating system as the settings below `system` say.                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "updraft/model/SystemKeeper.h"
#include "updraft/model/SystemReport.h"

namespace updraft::legacy
{

// Keeps the operating system as the settings below `system` say. It is looked at once in each run, before the fleet
// server hears from this computer.
class SystemCare
{
public:
    explicit SystemCare(Common& common);

    void keepSystem();
    void systemTold();

private:
    SystemKeeper systemKeeper();
    void noteSystem(const SystemKeeper::Outcome& out);
    static void addEvents(const SystemKeeper::Outcome& out, SystemReport* report); // what the server is told of it
    void forgetSystem();

    Common& m_common;
    bool m_looked = false;
};

} // namespace updraft::legacy
