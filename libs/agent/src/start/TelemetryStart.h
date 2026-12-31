// +--------------------------------------------------------------------------------------------------+
// | File:        TelemetryStart.h                                                                    |
// | Description: The facts about this machine that its owner lets the fleet have.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/MachineReports.h"

#include <memory>

namespace updraft::agent
{

class Catalogue;
class PackageDesk;
class SoftwareDesk;
class SystemDesk;
class TrustKeeper;
class VmDesk;

// The facts about this machine that its owner lets the fleet have.
class TelemetryStart
{
public:
    struct Around
    {
        const TrustKeeper& trust;
        const SystemDesk& system;
        const SoftwareDesk& software;
        const std::unique_ptr<Catalogue>& catalogue;
        const std::unique_ptr<PackageDesk>& packages;
        const std::unique_ptr<VmDesk>& vms;
    };

    static std::unique_ptr<MachineReports> make(const PartContext& c, const Around& around,
                                                MachineReports::Collect collect);

private:
    static void facts(const PartContext& c, const Around& around, TelemetryCollector::Inputs* in);
};

} // namespace updraft::agent
