#include "updraft/agent_install/Removal.h"

#include "ScriptHost.h"
#include "updraft/agent_install/InstallLogs.h"
#include "updraft/agent_run/AppImage.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/StateJournalSink.h"

namespace updraft::agent
{

using base::Fs;
using base::Json;

namespace
{

// The settings that say something about one installed product: they go with it.
const std::vector<std::string> kSettings
{
    "dir", "program", "external", "delivery", "undo.allowed", "pending", "skip", "self.bad"
};

}

AppImage::Placed Removal::placed(const Json& record, const std::string& stateDir, const std::string& product)
{
    return { record["application"].asString(), record["identifier"].asString(), Removal::areaFor(stateDir, product) };
}

bool Removal::isApplication(const Json& record)
{
    return record["installer"]["type"].asString() == "dmg";
}

Json Removal::recordOf(const StateDb& db, const std::string& product)
{
    const auto parsed = Json::parse(db.setting(Removal::vendorKey(product)));

    return parsed && parsed->isObject() ? *parsed : Json();
}

std::string Removal::refusal(const StateDb& db, const std::string& product)
{
    const Json record = recordOf(db, product);

    if (!record.isObject() || record.size() == 0)
    {
        return db.setting(scriptKey(product)).empty() || db.setting("dir." + product).empty() ? "by-hand" : "";
    }

    if (isApplication(record))
    {
        return record["application"].asString().empty() || record["identifier"].asString().empty() ? "by-hand" : "";
    }

    const auto spec = InstallerSpec::fromJson(record["installer"]);

    return spec && spec->uninstall && !spec->attended ? "" : "by-hand";
}

Removal::Result Removal::run(const Work& w, const Host& host)
{
    Result result;
    StateDb db;

    if (!db.open(w.database))
    {
        result.error = "cannot open the state database: " + db.lastError();
        return result;
    }

    const Json record = recordOf(db, w.product);

    if (!record.isObject() || record.size() == 0)
    {
        return package(w, db, host);
    }

    return isApplication(record) ? application(w, db, record, host) : vendor(w, db, record, host);
}

bool Removal::forget(StateDb& db, const Work& w, Result* r)
{
    r->ok = db.setSetting(hadKey(w.product), w.version) && db.removeProduct(w.job, w.product, kSettings);

    if (!r->ok)
    {
        r->error = "the removal could not be saved: " + db.lastError();
    }

    return r->ok;
}

// The journal stays until the database says that the product is gone: up to then a stop anywhere puts all of it back.
Removal::Result Removal::package(const Work& w, StateDb& db, const Host& host)
{
    Result result;
    setup::SetupOptions so;
    so.silent = true;
    so.systemOverride = w.config.system;
    so.allowForeignTarget = w.config.allowForeignTarget;
    so.root = base::Crypto::toBase64(w.config.rootCertificate);
    setup::SetupSession session(so);

    if (!session.loadRecorded(db.setting("dir." + w.product), db.setting(scriptKey(w.product)),
                              InstallLogs::read(db, w.product, w.version), &result.error))
    {
        return result;
    }

    const std::string backup = uds::Journal::backupDirFor(w.config.stateDir, w.job);
    uds::StateJournalSink sink(&db, w.job);

    session.setJournal(&sink, backup);
    session.setMode("uninstall", w.version);
    session.setCommitOnSuccess(false);

    ScriptHost sh(host, w.cancel);
    uds::RunResult run = session.uninstall(&sh);

    result.rolledBack = run.rolledBack;
    result.error = run.cancelled ? "cancelled" : run.error;

    if (!run.ok)
    {
        return result;
    }

    if (!forget(db, w, &result))
    {
        result.rolledBack = uds::recoverJob(&db, w.job, backup).ok;
        return result;
    }

    session.finishUninstall(&sh, &run);
    Fs::removeTree(backup);
    result.warnings = run.warnings;
    return result;
}

// Nothing of the vendor's work can be taken back.
Removal::Result Removal::vendor(const Work& w, StateDb& db, const Json& record, const Host& host)
{
    Result result;
    const auto spec = InstallerSpec::fromJson(record["installer"], &result.error);

    if (!spec)
    {
        return result;
    }

    ExternalInstaller::Host eh;
    eh.cancel = w.cancel;
    eh.line = host.line;
    const std::string file = record["file"].asString();
    const ExternalResult er = ExternalInstaller::uninstall(*spec, file, record["sha256"].asString(),
                                                           std::int64_t(record["size"].asNumber()), w.os, eh);

    result.error = er.error;

    if (er.ok && forget(db, w, &result) && er.rebootRequired)
    {
        result.warnings.push_back("the uninstaller asks for a restart (exit code " + std::to_string(er.exitCode) + ")");
    }

    return result;
}

Removal::Result Removal::application(const Work& w, StateDb& db, const Json& record, const Host& host)
{
    Result result;
    const AppImage::Placed app = placed(record, w.config.stateDir, w.product);
    const ExternalResult er = app.away();
    result.error = er.error;
    result.rolledBack = !er.ok;

    if (!er.ok)
    {
        return result;
    }

    if (!forget(db, w, &result))
    {
        result.rolledBack = app.back();
        return result;
    }

    if (host.line)
    {
        host.line("Removed " + app.application);
    }

    app.gone();
    return result;
}

Removal::Result Removal::recover(StateDb& db, const JobRecord& job, const std::string& stateDir)
{
    Result result;

    const Json record = recordOf(db, job.product);
    if (record.isObject() && record.size() > 0)
    {
        if (!isApplication(record))
        {
            result.error = "interrupted by a restart; how far the vendor's uninstaller came is not known";
            return result;
        }

        const AppImage::Placed app = placed(record, stateDir, job.product);

        result.rolledBack = Fs::existsAny(app.application) || app.back();
        result.error = result.rolledBack ? "interrupted by a restart; nothing was removed"
                                         : "interrupted by a restart; the application is in " + app.area;
        return result;
    }

    const std::string backup = uds::Journal::backupDirFor(stateDir, job.id);
    const uds::RollbackReport report = uds::recoverJob(&db, job.id, backup);

    result.rolledBack = report.ok;
    result.warnings = report.warnings;
    result.error =
        report.ok ? "interrupted by a restart; everything was put back" : base::Text::join(report.warnings, "; ");

    if (!report.ok)
    {
        return result;
    }

    db.clearJournal(job.id);
    Fs::removeTree(backup);
    return result;
}

} // namespace updraft::agent
