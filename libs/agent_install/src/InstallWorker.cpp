#include "updraft/agent_install/InstallWorker.h"

#include "updraft/agent_install/VendorInstalls.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/state/StateDb.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"
#include "WorkerHost.h"

namespace updraft::agent
{

InstallWorker::Done InstallWorker::run(const InstallWork& work, const Events& events)
{
    Done done;
    StateDb db;

    if (!db.open(work.dbFile))
    {
        done.result.error = "cannot open the state database: " + db.lastError();
        return done;
    }

    uds::StateJournalSink sink(&db, work.id);
    setup::SetupOptions options;
    options.package = work.pkg;
    options.trustedSha256 = work.sha; // from the signed manifest: stands in for a package signature
    options.root = base::Crypto::toBase64(work.cfg.rootCertificate); // an activation server has to be of this fleet
    options.instDir = work.instDir;
    options.silent = true;
    options.systemOverride = work.cfg.system;
    options.allowForeignTarget = work.cfg.allowForeignTarget;
    setup::SetupSession session(options);

    session.setLoadProgress(events.preparing);

    if (!session.load(&done.result.error))
    {
        return done;
    }

    session.setJournal(&sink, uds::Journal::backupDirFor(work.stateDir, work.id));
    session.setMode(work.mode, work.from);

    WorkerHost host;
    host.cancelFlag = work.cancel;
    host.pauseFlag = work.pause;
    host.onHold = events.holding;
    host.onProgress = events.operation;
    host.onStep = events.step;
    host.onDetail = events.line;

    done.result = session.install(&host);

    if (done.result.ok)
    {
        done.installedIn = session.installDir();
        done.program = session.recordedProgram();
    }

    return done;
}

ExternalResult InstallWorker::runVendor(const VendorWork& work, const std::function<void(const std::string&)>& line)
{
    ExternalInstaller::Host host;
    host.cancel = work.cancel;
    host.apps = work.apps;
    host.line = line;

    ExternalResult external;
    const bool replaces = work.old.size() > 0;

    if (replaces)
    {
        external = VendorInstalls::remove(work.old, work.os, host);
    }

    const bool gone = external.ok;

    if (!replaces || gone)
    {
        external = ExternalInstaller::run(work.spec, work.file, work.sha, work.size, work.os, host);
    }

    external.uninstalled = gone;

    // multi-gigabyte installers do not stay in the cache once they have done their job, unless the uninstaller
    // needs the file
    if (external.ok && !ExternalInstaller::staysCached(work.spec))
    {
        base::Fs::remove(work.file);
    }

    return external;
}

} // namespace updraft::agent
