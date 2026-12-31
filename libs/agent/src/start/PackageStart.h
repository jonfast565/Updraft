// +--------------------------------------------------------------------------------------------------+
// | File:        PackageStart.h                                                                      |
// | Description: The packages of the operating system.                                               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"
#include "updraft/agent/Catalogue.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"

#include <memory>

namespace updraft::agent
{

class PackageDesk;

// The packages of the operating system.
class PackageStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<PackageDesk>& part, const std::vector<std::string>& dirs,
                      const SoftwareDesk& software, const std::unique_ptr<Catalogue>& catalogue,
                      const std::unique_ptr<PolicyDesk>& policies, const std::unique_ptr<ReleaseDesk>& releases);
};

} // namespace updraft::agent
