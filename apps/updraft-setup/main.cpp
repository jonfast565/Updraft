// updraft-setup: installer / uninstaller front-end. Silent (/S) runs need no display; otherwise a QWizard is shown.
// With a package appended to this executable (updraftctl sfx) it is a single-file installer.
#include "updraft/setup/Elevation.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/core/Progress.h"
#include <QCoreApplication>
#include <QTextStream>
#include <functional>
// UPDRAFT_SETUP_CLI_ONLY builds the self-contained stub (no Widgets, no wizard): silent installs only.
#ifndef UPDRAFT_SETUP_CLI_ONLY
#include "updraft/setup_ui/SetupWizard.h"
#include <QApplication>
#include <QMessageBox>
#include <QProgressDialog>
#endif

using namespace updraft;
using namespace updraft::setup;

namespace {
enum Exit { Ok = 0, Failed = 1, Cancelled = 2, Usage = 3, NoElevation = 4, ActivationFailed = 5, RequirementsNotMet = 6 };

// Silent runs: details on stdout as before, plus a progress bar on stderr when it is a terminal.
struct PrintHost : uds::Host {
    ConsoleProgress &bar;
    uds::OpProgress p;
    QString verb;
    bool verbose = false;      // --verbose: every step too, as in the --log file
    std::function<QString(const QString &)> redact;   // masks the license key
    PrintHost(ConsoleProgress &b, QString v, bool verb_, std::function<QString(const QString &)> r)
        : bar(b), verb(std::move(v)), verbose(verb_), redact(std::move(r)) {}
    void detail(const std::string &l) override { bar.note(redact(QString::fromStdString(l))); }
    void progress(int i, int n, const std::string &d) override
    {
        if (verbose) if (const QString l = updraft::setup::stepLine(i, n, QString::fromStdString(d)); !l.isEmpty()) bar.note(redact(l));
        p.op(i, n, d);
        show();
    }
    void stepProgress(std::int64_t done, std::int64_t total, const std::string &item) override { p.step(done, total, item); show(); }
    void show()
    {
        const QString item = QString::fromStdString(p.item());
        bar.update(p.fraction(), QStringLiteral("%1: step %2 of %3%4").arg(verb).arg(p.index() + 1).arg(p.count()).arg(item.isEmpty() ? QString() : QStringLiteral(" · ") + item));
    }
};
}

int main(int argc, char **argv)
{
    QStringList args;
    for (int i = 1; i < argc; ++i) args << QString::fromLocal8Bit(argv[i]);
    SetupOptions opt = parseSetupArgs(args);
    QTextStream err(stderr);
    if (!opt.error.isEmpty()) { err << "updraft-setup: " << opt.error << "\n" << setupUsage(); return Usage; }
    if (opt.help) { QTextStream(stdout) << setupUsage(); return Ok; }

    // A silent run must not need a display; the wizard needs QApplication.
    std::unique_ptr<QCoreApplication> app;
#ifdef UPDRAFT_SETUP_CLI_ONLY
    if (!opt.silent) { err << "updraft-setup: this installer build has no wizard; pass /S (see --help)\n"; return Usage; }
    app = std::make_unique<QCoreApplication>(argc, argv);
#else
    if (opt.silent) app = std::make_unique<QCoreApplication>(argc, argv);
    else app = std::make_unique<QApplication>(argc, argv);
#endif
    QCoreApplication::setApplicationName(QStringLiteral("updraft-setup"));
#ifndef UPDRAFT_SETUP_CLI_ONLY
    updraft::setup_ui::installTranslations(opt.language);
#endif

    auto fail = [&](const QString &msg, int code) {
        if (opt.silent) err << "updraft-setup: " << msg << '\n';
#ifndef UPDRAFT_SETUP_CLI_ONLY
        else QMessageBox::critical(nullptr, QStringLiteral("Setup"), msg);
#else
        else err << "updraft-setup: " << msg << '\n';
#endif
        return code;
    };

    SetupSession session(opt);
    QString e;
    // Preparing a large package (copy, hash, unpack) takes a while before anything else can be shown.
    std::unique_ptr<ConsoleProgress> prepBar;
    if (opt.silent && !opt.uninstall) {
        prepBar = std::make_unique<ConsoleProgress>();
        session.setLoadProgress([&](double f, const QString &stage) { prepBar->update(f, stage); });
    }
#ifndef UPDRAFT_SETUP_CLI_ONLY
    std::unique_ptr<QProgressDialog> prepDialog;
    if (!opt.silent && !opt.uninstall) {
        prepDialog = std::make_unique<QProgressDialog>(QObject::tr("Preparing setup…"), QString(), 0, 1000);
        prepDialog->setWindowTitle(QStringLiteral("Setup"));
        prepDialog->setMinimumDuration(400);                  // small packages never show it
        prepDialog->setAutoClose(true);
        session.setLoadProgress([&](double f, const QString &stage) {
            prepDialog->setLabelText(QObject::tr("Preparing setup: %1…").arg(stage.toLower()));
            prepDialog->setValue(int(f * 1000));
            QCoreApplication::processEvents(QEventLoop::ExcludeUserInputEvents);
        });
    }
#endif
    const bool modify = !opt.modifyDir.isEmpty(), repair = !opt.repairDir.isEmpty();
    if (opt.uninstall) {
        if (opt.uninstallDir.isEmpty()) return fail(QStringLiteral("--uninstall needs the installation directory"), Usage);
        if (!session.loadInstalled(opt.uninstallDir, &e)) return fail(e, Failed);
    } else if (modify || repair) {
        if (!session.loadForMaintenance(modify ? opt.modifyDir : opt.repairDir,
                                        modify ? SetupSession::Maintenance::Modify : SetupSession::Maintenance::Repair, &e)) {
            prepBar.reset();
            return fail(e, Failed);
        }
    } else if (!session.load(&e)) {
        prepBar.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
        prepDialog.reset();
#endif
        return fail(e, Failed);
    }
    if (prepBar) prepBar->finish();
    prepBar.reset();
#ifndef UPDRAFT_SETUP_CLI_ONLY
    prepDialog.reset();
#endif

    // Relaunch with elevation when the script asks for it (never for dry runs, sandboxes or when already elevated).
    if (session.needsElevation() && !opt.dryRun && opt.sandbox.isEmpty() && !opt.elevated) {
        int code = 0;
        std::string why;
        std::vector<std::string> args;
        for (const QString &a : app->arguments().mid(1)) args.push_back(a.toStdString());
        if (!updraft::setup::Elevation::relaunch(updraft::setup::Elevation::childArguments(args, session.packageSha256().toStdString()), &code, &why))
            return fail(QStringLiteral("administrator rights are required: %1").arg(QString::fromStdString(why)), NoElevation);
        return code;
    }

    if (!opt.uninstall && session.packageTrust().isEmpty())
        err << "updraft-setup: warning: the package was not signature-checked (this installer has no publisher key; see --public-key)\n";
    if (opt.silent) {
        ConsoleProgress bar;
        PrintHost host(bar, opt.uninstall ? QStringLiteral("Removing") : modify ? QStringLiteral("Changing") : repair ? QStringLiteral("Repairing") : QStringLiteral("Installing"), opt.verbose,
                       [&session](const QString &l) { return session.redact(l); });
        const uds::RunResult r = opt.uninstall ? session.uninstall(&host) : session.install(&host);
        if (r.ok) bar.finish();
        if (opt.verbose) for (const QString &l : updraft::setup::resultLines(r, opt.uninstall)) err << session.redact(l) << '\n';
        for (const std::string &w : r.warnings) err << "warning: " << session.redact(QString::fromStdString(w)) << '\n';
        if (!r.ok) {
            err << "updraft-setup: " << (r.cancelled ? "cancelled" : session.redact(QString::fromStdString(r.error))) << (r.rolledBack ? " (rolled back)" : "") << '\n';
            return r.cancelled ? Cancelled : session.activationFailed() ? ActivationFailed : session.requirementsFailed() ? RequirementsNotMet : Failed;
        }
        return Ok;
    }

#ifdef UPDRAFT_SETUP_CLI_ONLY
    return Usage;   // unreachable: non-silent runs were refused above
#else
    using updraft::setup_ui::SetupWizard;
    SetupWizard wizard(session, opt.uninstall ? SetupWizard::Uninstall : modify ? SetupWizard::Modify : repair ? SetupWizard::Repair : SetupWizard::Install);
    wizard.show();
    app->exec();
    if (!wizard.finished()) return Cancelled;
    return wizard.result().ok ? Ok : Failed;
#endif
}
