#include "RemovalWay.h"

#include "updraft/agent_install/Removal.h"

#include <thread>
#include <utility>

namespace updraft::agent
{

void RemovalWay::start(InstallJob& j)
{
    j.phase = "remove";
    m_tools.teller.progress(j, "remove", 0, "Removing " + j.spec.product);

    Removal::Work otherWork
    {
        j.id,
        j.spec.product,
        j.spec.version,
        m_tools.config.stateDir + "/updraft.db",
        m_tools.config.platform.substr(0, m_tools.config.platform.find('-')),
        m_tools.config,
        &j.cancel
    };

    auto work = [this, otherWork = std::move(otherWork)]
    {
        Removal::Host host;

        host.line = m_tools.teller.workerEvents(m_tools.course, otherWork.job).line;

        host.progress = [this, id = otherWork.job](int i, int n, const std::string& d)
        {
            auto showOperation = [this, i, n, d](InstallJob& j)
            {
                m_tools.teller.progress(j, "remove", n > 0 ? double(i) / n : 0, d,
                                        base::Json().set("opIndex", i).set("opCount", n));
            };

            m_tools.course.later(id, std::move(showOperation));
        };

        const Removal::Result result = Removal::run(otherWork, host);

        auto finishJobNow = [this, result](InstallJob&)
        {
            m_tools.course.removed(result);
        };

        m_tools.course.later(otherWork.job, std::move(finishJobNow));
    };

    j.thread = std::thread(std::move(work));
}

std::string RemovalWay::stopRefusal(const InstallJob& j) const
{
    return m_tools.vendors.record(j.spec.product).size() > 0 ? "not-stoppable" : "";
}

} // namespace updraft::agent
