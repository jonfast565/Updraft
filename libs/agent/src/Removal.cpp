#include "updraft/agent/Removal.h"

#include "updraft/agent/AppImage.h"
#include "updraft/agent/ExternalInstaller.h"
#include "updraft/agent/InstallLogs.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/setup/SetupSession.h"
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

AppImage::Placed placed(const Json& record, const std::string& stateDir, const std::string& product)
{
    return { record["application"].asString(), record["identifier"].asString(), Removal::areaFor(stateDir, product) };
}

bool isApplication(const Json& record)
{
    return record["installer"]["type"].asString() == "dmg";
}

Json recordOf(const StateDb& db, const std::string& product)
{
    const auto j = Json::parse(db.setting(Removal::vendorKey(product)));
    return j && j->isObject() ? *j : Json();
}

struct ScriptHost : uds::Host
{
    ScriptHost(const Removal::Host& h, const std::atomic<bool>* c)
        : to(h),
          cancel(c)
    {}

    void detail(const std::string& l) override
    {
        if (to.line)
        {
            to.line(l);
        }
    }

    void progress(int i, int n, const std::string& d) override
    {
        if (to.progress)
        {
            to.progress(i, n, d);
        }
    }

    bool cancelled() override { return cancel && cancel->load(); }

    const Removal::Host& to;
    const std::atomic<bool>* cancel;
};

} // namespace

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
    Result r;
    StateDb db;

    if (!db.open(w.database))
    {
        r.error = "cannot open the state database: " + db.lastError();
        return r;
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
    Result r;
    setup::SetupOptions so;
    so.silent = true;
    so.systemOverride = w.config.system;
    so.allowForeignTarget = w.config.allowForeignTarget;
    so.root = base::Crypto::toBase64(w.config.rootCertificate);
    setup::SetupSession session(so);

    if (!session.loadRecorded(db.setting("dir." + w.product), db.setting(scriptKey(w.product)),
                              InstallLogs::read(db, w.product, w.version), &r.error))
    {
        return r;
    }

    const std::string backup = uds::Journal::backupDirFor(w.config.stateDir, w.job);
    uds::StateJournalSink sink(&db, w.job);
    session.setJournal(&sink, backup);
    session.setMode("uninstall", w.version);
    session.setCommitOnSuccess(false);
    ScriptHost sh(host, w.cancel);
    uds::RunResult run = session.uninstall(&sh);
    r.rolledBack = run.rolledBack;
    r.error = run.cancelled ? "cancelled" : run.error;

    if (!run.ok)
    {
        return r;
    }

    if (!forget(db, w, &r))
    {
        r.rolledBack = uds::recoverJob(&db, w.job, backup).ok;
        return r;
    }

    session.finishUninstall(&sh, &run);
    Fs::removeTree(backup);
    r.warnings = run.warnings;
    return r;
}

// Nothing of the vendor's work can be taken back.
Removal::Result Removal::vendor(const Work& w, StateDb& db, const Json& record, const Host& host)
{
    Result r;
    const auto spec = InstallerSpec::fromJson(record["installer"], &r.error);

    if (!spec)
    {
        return r;
    }

    ExternalInstaller::Host eh;
    eh.cancel = w.cancel;
    eh.line = host.line;
    const std::string file = record["file"].asString();
    const ExternalResult er = ExternalInstaller::uninstall(*spec, file, record["sha256"].asString(),
                                                           std::int64_t(record["size"].asNumber()), w.os, eh);
    r.error = er.error;

    if (er.ok && forget(db, w, &r) && er.rebootRequired)
    {
        r.warnings.push_back("the uninstaller asks for a restart (exit code " + std::to_string(er.exitCode) + ")");
    }

    return r;
}

Removal::Result Removal::application(const Work& w, StateDb& db, const Json& record, const Host& host)
{
    Result r;
    const AppImage::Placed app = placed(record, w.config.stateDir, w.product);
    const ExternalResult er = app.away();
    r.error = er.error;
    r.rolledBack = !er.ok;

    if (!er.ok)
    {
        return r;
    }

    if (!forget(db, w, &r))
    {
        r.rolledBack = app.back();
        return r;
    }

    if (host.line)
    {
        host.line("Removed " + app.application);
    }

    app.gone();
    return r;
}

Removal::Result Removal::recover(StateDb& db, const JobRecord& job, const std::string& stateDir)
{
    Result r;

    const Json record = recordOf(db, job.product);
    if (record.isObject() && record.size() > 0)
    {
        if (!isApplication(record))
        {
            r.error = "interrupted by a restart; how far the vendor's uninstaller came is not known";
            return r;
        }

        const AppImage::Placed app = placed(record, stateDir, job.product);
        r.rolledBack = Fs::existsAny(app.application) || app.back();
        r.error = r.rolledBack ? "interrupted by a restart; nothing was removed"
                               : "interrupted by a restart; the application is in " + app.area;
        return r;
    }

    const std::string backup = uds::Journal::backupDirFor(stateDir, job.id);
    const uds::RollbackReport report = uds::recoverJob(&db, job.id, backup);
    r.rolledBack = report.ok;
    r.warnings = report.warnings;
    r.error = report.ok ? "interrupted by a restart; everything was put back" : base::Text::join(report.warnings, "; ");

    if (!report.ok)
    {
        return r;
    }

    db.clearJournal(job.id);
    Fs::removeTree(backup);
    return r;
}

} // namespace updraft::agent
