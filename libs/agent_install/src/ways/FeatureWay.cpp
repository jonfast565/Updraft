#include "FeatureWay.h"

#include "updraft/agent_install/OwnPackage.h"
#include "updraft/model/SoftwareOffer.h"

#include <thread>
#include <utility>

namespace updraft::agent
{

void FeatureWay::start(InstallJob& j)
{
    if (!m_tools.host.consoleLacks().empty())
    {
        m_tools.course.fail("verify", SoftwareOffer::text(m_tools.host.consoleLacks()));
        return;
    }

    j.phase = "install";
    m_tools.teller.progress(j, "install", 0, "Windows Installer adds it");

    auto install = [this, id = j.id, config = m_tools.config]
    {
        uds::RunResult result;
        result.error = OwnPackage::addFleet(config);
        result.ok = result.error.empty();

        auto report = [this, result](InstallJob& job)
        {
            m_tools.course.installed(job, result);
        };

        m_tools.course.later(id, std::move(report));
    };

    j.thread = std::thread(std::move(install));
}

} // namespace updraft::agent
