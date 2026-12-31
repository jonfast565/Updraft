// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsPosture.h                                                                    |
// | Description: Windows' protection settings: native APIs and registry reads, and PowerShell only   |
// |              for Windows Update.                                                                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_facts/Posture.h"
#include "updraft/machine_facts/PostureCollector.h"

namespace updraft::agent
{

// Windows' protection settings: native APIs and registry reads, and PowerShell only for Windows Update.
class WindowsPosture
{
public:
    static Posture read(const PostureCollector::Cancelled& cancelled);

private:
    static std::wstring systemDrive();
    static PostureFact diskEncryption();
    static PostureFact firewall();
    static PostureFact secureBoot();
    static PostureFact rebootPending();

    static void addWaitingUpdates(std::map<std::string, PostureFact>* facts,
                                  const PostureCollector::Cancelled& cancelled);
    static PostureFact updatesPaused();
};

} // namespace updraft::agent
