#include "PartStarter.h"

#include "../fleet/FleetSide.h"
#include "../software/ProductList.h"

#include "AccountStart.h"
#include "BundleStart.h"
#include "FetchStart.h"
#include "FilesStart.h"
#include "MessageStart.h"
#include "NetbootStart.h"
#include "PackageStart.h"
#include "ReportStart.h"
#include "RestartStart.h"
#include "ScriptStart.h"
#include "SelfServiceStart.h"
#include "SessionStart.h"
#include "TaskStart.h"
#include "TelemetryStart.h"
#include "VmStart.h"

namespace updraft::agent
{

PartStarter::PartStarter(const Around& around, RunningParts& parts)
    : m_around(around),
      m_parts(parts),
      m_context
      {
          around.config, around.db, around.voice, around.scheduler, around.fleet.link(), around.fleet.results(),
          parts.told, around.work
      }
{
    m_parts.fetches = FetchStart::make(m_context, m_around.http);
}

PartStarter::~PartStarter()
{
    end();
    m_parts.messages.reset();
    m_parts.tasks.reset();
    m_parts.restarts.reset();
    m_parts.wakeSender.reset();
    m_parts.fetches.reset();
    m_parts.told.reset();
}

void PartStarter::prepare()
{
    // Before anything that has something to tell.
    m_parts.reports =
        TelemetryStart::make(m_context,
                             {
                                 m_around.trust, m_around.fleet.system(), m_around.software, m_around.catalogue,
                                 m_parts.packages, m_parts.vms
                             },
                             { m_around.access.posture, m_around.access.disks, m_around.access.accounts });
    m_parts.told = ReportStart::make(m_context);
    m_parts.scripts = ScriptStart::make(m_context);
}

void PartStarter::end()
{
    m_around.fleet.nearby().end();
    m_parts.netboot.reset();
    m_parts.packages.reset();
    m_parts.vms.reset();
    m_parts.reports.reset();
    m_around.fleet.system().end();
    m_parts.self.reset();
    m_parts.adminTerms.reset();
    m_parts.accountKeeper.reset();
    m_parts.sessions.reset();
    m_parts.queueReports.reset();
    m_parts.fileJobs.reset();
    m_parts.files.reset();
    m_parts.bundles.reset();
    m_parts.scripts.reset();
}

void PartStarter::start()
{
    m_around.selfUpdate.resume();
    m_around.software.products().refresh();
    m_parts.fetches->resume();
    NetbootStart::start(m_context, m_parts.netboot, m_around.reactor, m_parts.vms);
    m_around.fleet.nearby().begin();
    PackageStart::start(m_context, m_parts.packages, m_around.access.packageTools, m_around.software,
                        m_around.catalogue, m_around.policy, m_around.releases);
    VmStart::start(m_context, m_parts.vms, m_parts.reports);
    FilesStart::start(m_context, m_parts, m_around.trust);
    SessionStart::start(m_context, m_parts.sessions, m_around.trust, m_around.access.relay, m_around.access.machine,
                        m_parts.files.get());
    RestartStart::start(m_context, m_parts.restarts, m_around.access.restarter);
    TaskStart::start(m_context, m_parts.tasks, m_around.trust, m_parts.scripts);
    MessageStart::start(m_context, m_parts.messages);
    startPersonal();
    m_around.fleet.system().begin();
    BundleStart::start(m_context, m_parts.bundles, m_parts.vms);

    if (m_around.config.wakeSend)
    {
        m_parts.wakeSender = std::make_unique<WakeSender>(m_around.scheduler, m_around.access.wakeTo);
    }

    m_around.fleet.link().join();
    m_around.fleet.link().listen();
}

// Its accounts, and what whoever sits at it may do.
void PartStarter::startPersonal()
{
    const auto termsChanged = [this]
    {
        m_parts.reports->accountsChanged();
        m_around.fleet.state().reportTerms();

        if (m_parts.self)
        {
            m_parts.self->rights().changed();
        }
    };

    m_parts.accountKeeper = AccountStart::makeKeeper(m_context, m_around.access.accounts, m_parts.reports);
    m_parts.adminTerms = AccountStart::makeTerms(m_context, m_parts.accountKeeper, termsChanged);
    SelfServiceStart::start(m_context, m_parts.self,
                            {
                                m_parts.restarts, m_parts.adminTerms, m_around.access.accounts, m_around.access.machine,
                                m_around.access.disks, m_around.access.mayChangeAccounts
                            });
}

} // namespace updraft::agent
