#include "PackageStart.h"

#include "../software/ProductList.h"
#include "../software/SystemSoftware.h"

#include "updraft/agent/Catalogue.h"
#include "updraft/agent/PolicyDesk.h"
#include "updraft/agent/ReleaseDesk.h"
#include "updraft/agent/SoftwareDesk.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/agent_work/PackageDesk.h"
#include "updraft/agent_work/PackageJob.h"
#include "updraft/model/GoingBack.h"
#include "updraft/rule_lang/Packages.h"

#include <utility>

namespace updraft::agent
{

void PackageStart::start(const PartContext& c, std::unique_ptr<PackageDesk>& part, const std::vector<std::string>& dirs,
                         const SoftwareDesk& software, const std::unique_ptr<Catalogue>& catalogue,
                         const std::unique_ptr<PolicyDesk>& policies, const std::unique_ptr<ReleaseDesk>& releases)
{
    PackageDesk::Host host;

    host.granted = [&c, &software, &catalogue](const std::string& name)
    {
        return catalogue->systemNames(software.products().manager(), c.voice.now()).contains(name);
    };

    host.products = [&software]
    {
        return software.products().ofSystem();
    };

    host.changed = [&software](const fleet::Packages& packages, const PackageJob::Result& result)
    {
        software.system().changed(packages, result);
    };

    host.installed = [&software](const std::string& product, const std::string& version)
    {
        return software.system().installed(product, version);
    };

    host.mayGoBack = [&policies, &releases](const ProductConfig& product, const std::string& had, const std::string& to,
                                            const GoingBack::Older& older)
    {
        const auto policy = policies->stored();

        return policy && releases->goingBack(*policy).allowed(releases->context(product), had, to, older);
    };

    host.record = [&c](const std::string& level, const std::string& product, const std::string& text)
    {
        c.voice.record(level, product, text);
    };

    host.log = [&c](const std::string& level, const std::string& text)
    {
        c.voice.log(level, {}, text);
    };

    part = std::make_unique<PackageDesk>(c.config, c.db, c.scheduler, *c.told, dirs, std::move(host));

    part->begin();
}

} // namespace updraft::agent
