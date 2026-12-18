#pragma once
#include "updraft/package/Package.h"
#include "updraft/setup/ActivationClient.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/uds/Interpreter.h"

#include <QTemporaryDir>
#include <memory>

namespace updraft::setup {

// The activity log's lines, shared by the --log file and the wizard's log pane so both read the same:
// one line per step ("" for DetailPrint, whose own text follows), then what happened at the end (warnings, rollback, the result).
UPDRAFT_SETUP_EXPORT QString stepLine(int index, int count, const QString &detail);
UPDRAFT_SETUP_EXPORT QStringList resultLines(const uds::RunResult &r, bool uninstall = false);

// Decorator (GoF): forwards to another Host and appends every line to a log file.
class UPDRAFT_SETUP_EXPORT LoggingHost : public uds::Host {
public:
    // `redact` rewrites each line before it is written (the session masks the license key).
    LoggingHost(uds::Host *inner, const QString &logFile, std::function<QString(const QString &)> redact = {})
        : m_inner(inner), m_log(logFile), m_redact(std::move(redact)) {}
    void detail(const QString &line) override;
    void progress(int i, int n, const QString &d) override { if (const QString l = stepLine(i, n, d); !l.isEmpty()) write(l); if (m_inner) m_inner->progress(i, n, d); }
    void stepProgress(qint64 done, qint64 total, const QString &item) override { if (m_inner) m_inner->stepProgress(done, total, item); }
    void finished(const uds::RunResult &r, bool uninstall) { for (const QString &l : resultLines(r, uninstall)) write(l); }
    QString messageBox(const QString &type, const QString &text, const QString &sd) override;
    bool cancelled() override { return m_inner && m_inner->cancelled(); }
private:
    void write(const QString &line);
    uds::Host *m_inner;
    QString m_log;
    std::function<QString(const QString &)> m_redact;
};

// Everything a front-end (silent CLI, QWizard, tests) needs, without any UI dependency: opens the package
// (a file or the one embedded in this executable), exposes pages/sections, runs install or uninstall, and keeps
// the on-disk record (<installDir>/.updraft) that makes `--uninstall` possible.
class UPDRAFT_SETUP_EXPORT SetupSession {
public:
    explicit SetupSession(SetupOptions options);
    ~SetupSession();

    bool load(QString *err);                                  // open + extract the package, read install.udsc
    // Told how far load() is (0..1) and what it is doing; load() can take a while for a large package.
    void setLoadProgress(std::function<void(double fraction, const QString &stage)> f) { m_loadProgress = std::move(f); }
    bool loadInstalled(const QString &installDir, QString *err);   // uninstall mode: read the record
    // Modify / Repair an installation: reads its record (what was installed, with which sections and answers) and
    // loads the package: options().package if given, else the copy the record keeps (scripts whose
    // AddUninstallEntry has /modify keep one). install() then changes the sections (modify) or runs the
    // install again with the recorded answers (repair). Activation is not asked again.
    enum class Maintenance { Modify, Repair };
    bool loadForMaintenance(const QString &installDir, Maintenance kind, QString *err);
    bool maintaining() const { return m_mode == u"modify" || m_mode == u"repair"; }
    QString mode() const { return m_mode; }
    // Section keys (id, else name) that are installed now (modify) or will be (install).
    QStringList installedSections() const { return m_installedSections; }
    QStringList selectedSections() const;

    const uds::Program &program() const { return m_program; }
    QString language() const;                                  // --lang / system locale
    QString text(const QString &scriptText) const;             // wizard text with LangStrings expanded
    const pkg::PackageListing &listing() const { return m_listing; }
    const SetupOptions &options() const { return m_options; }

    QString installDir() const;                               // explicit choice, else the script's default
    QString packageSha256() const { return m_packageSha256; }   // of the private copy that was loaded
    // How the package was authenticated: "signature", "manifest" (an embedder's trusted hash) or "" (not at all).
    QString packageTrust() const { return m_packageTrust; }
    void setInstallDir(const QString &dir) { m_options.instDir = dir; }
    // Custom pages: the wizard stores each page's answers here; fillPageAnswers() adds defaults for unanswered fields
    // (silent runs) and validates everything, so a script cannot start with an unacceptable value.
    void setAnswer(const QString &var, const QString &value) { m_options.vars.insert(var.toUpper(), value); }
    bool fillPageAnswers(QString *err);
    bool checkPage(const uds::PageIR &page, QString *why) const;
    QString expand(const QString &scriptText) const;          // $INSTDIR etc. as the install would see them now

    // License activation (`Activation` in the script). The wizard checks the key when its page is left; install()
    // checks it first if that has not happened (silent runs). An approved key fills the /out variables and $ACTIVATION.
    const uds::ActivationIR &activation() const { return m_program.activation; }
    bool activationPending() const;                          // needed and not yet done for the key as it is now
    ActivationClient::Request activationRequest() const;
    // Applies an outcome: true when the install may go ahead (approved, or unreachable with /offline allow).
    bool acceptActivation(const ActivationOutcome &o, QString *why);
    bool activationFailed() const { return m_activationFailed; }   // install() stopped because of it (exit code)
    // `Requires` against this computer (nothing is installed). install() stops before any op when one is unmet and
    // the package has no installer for it; requirementsFailed() then says so (exit code 6).
    QList<uds::RequirementStatus> requirements() const;
    bool requirementsFailed() const { return m_requirementsFailed; }
    QString activationKey() const;
    // A log line with the license key masked (every log path goes through this).
    QString redact(const QString &line) const;
private:
    bool m_pageAnswersApplied = false;
    bool m_commitOnSuccess = true;
    uds::FaultInjection m_faults;
public:   // the page's /validate function, if any
    void setSections(const QStringList &ids) { m_options.sections = ids; m_options.sectionsGiven = true; }
    QString licenseText() const;                              // first `Page license <file>` (read from the payload)
    // Absolute path of a payload file named by the script (WizardIcon / WizardImage), or "" when it is missing or would
    // lead outside the payload.
    QString payloadFile(const QString &rel) const;
    qint64 freeBytes(const QString &dir) const;
    // Hooks for the agent: a durable journal (with a persistent backup dir) and the run mode.
    void setJournal(uds::JournalSink *sink, const QString &backupDir) { m_sink = sink; m_backupDir = backupDir; }
    void setMode(const QString &mode, const QString &prevVersion) { m_mode = mode; m_prev = prevVersion; }
    void setCommitOnSuccess(bool c) { m_commitOnSuccess = c; }    // false: keep the journal for a later rollback (updraft-swap)
    void setFaults(const uds::FaultInjection &f) { m_faults = f; }
    bool needsElevation() const;                              // script asks for admin and this process is not elevated
    bool offersModify() const;
    static QString bundledPackage();                          // <App>.app/Contents/Resources/setup.upkg, when run from one                                // an AddUninstallEntry with /modify (the record keeps the package)

    uds::RunResult install(uds::Host *host);
    uds::RunResult uninstall(uds::Host *host);

private:
    uds::RunOptions runOptions(uds::Host *host) const;
    void deactivateSeat(uds::Host *host, uds::RunResult *r);

    SetupOptions m_options;
    QTemporaryDir m_work;
    QString m_packageSha256;
    QString m_packageTrust;
    std::function<void(double, const QString &)> m_loadProgress;
    uds::Program m_program;
    uds::Program m_uninstallProgram;   // from uninstall.udsc when the package has one
    pkg::PackageListing m_listing;
    QString m_payloadDir;
    QList<InstallLogEntry> m_installedLog;
    QStringList m_installedSections;
    QString m_installedDir;
    uds::JournalSink *m_sink = nullptr;
    QString m_backupDir;
    QString m_mode = QStringLiteral("install");
    QString m_prev;
    QString m_activatedKey;          // the key the server approved (or accepted offline)
    QString m_activationState;       // "online" | "offline"
    bool m_activationFailed = false;
    bool m_requirementsFailed = false;
};

} // namespace updraft::setup
