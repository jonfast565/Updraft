// +--------------------------------------------------------------------------------------------------+
// | File:        SetupSession.h                                                                      |
// | Description: Everything a front-end (silent CLI, wizard, tests) needs, without any UI            |
// |              dependency: opens the package (a file or the one embedded in this executable),      |
// |              exposes pages/sections, runs install or uninstall, and keeps the on-disk record     |
// |              (<installDir>/.updraft) that makes `--uninstall` possible.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/package/PackageListing.h"
#include "updraft/setup/ActivationClient.h"
#include "updraft/setup/ActivationOutcome.h"
#include "updraft/setup/LoggingHost.h"
#include "updraft/setup/SetupOptions.h"
#include "updraft/uds/ActivationIR.h"
#include "updraft/uds/FaultInjection.h"
#include "updraft/uds/Host.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/PageIR.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RequirementStatus.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/RunResult.h"
#include "updraft/uds/Undo.h"

#include <functional>
#include <map>
#include <string>
#include <vector>

namespace updraft::setup
{

// Everything a front-end (silent CLI, wizard, tests) needs, without any UI dependency: opens the package
// (a file or the one embedded in this executable), exposes pages/sections, runs install or uninstall, and keeps
// the on-disk record (<installDir>/.updraft) that makes `--uninstall` possible.
class UPDRAFT_SETUP_EXPORT SetupSession
{
public:
    explicit SetupSession(SetupOptions options);
    ~SetupSession();

    bool load(std::string* err); // open + extract the package, read install.udsc

    // Told how far load() is (0..1) and what it is doing; load() can take a while for a large package.
    void setLoadProgress(std::function<void(double fraction, const std::string& stage)> f)
    {
        m_loadProgress = std::move(f);
    }

    bool loadInstalled(const std::string& installDir, std::string* err); // uninstall mode: read the record
    // The same from a record its caller keeps: the program text that recordedProgram() gave after the install, and the
    // log.
    bool loadRecorded(const std::string& installDir, const std::string& programText, InstallLog log, std::string* err);

    std::string recordedProgram() const { return uninstallProgram().dump(); }
    // Modify / Repair an installation: reads its record (what was installed, with which sections and answers) and
    // loads the package: options().package if given, else the copy the record keeps (scripts whose
    // AddUninstallEntry has /modify keep one). install() then changes the sections (modify) or runs the
    // install again with the recorded answers (repair). Activation is not asked again.
    enum class Maintenance
    {
        Modify,
        Repair
    };
    bool loadForMaintenance(const std::string& installDir, Maintenance kind, std::string* err);

    bool maintaining() const { return m_mode == "modify" || m_mode == "repair"; }

    const std::string& mode() const { return m_mode; }

    // Section keys (id, else name) that are installed now (modify) or will be (install).
    const std::vector<std::string>& installedSections() const { return m_installedSections; }

    std::vector<std::string> selectedSections() const;

    const uds::Program& program() const { return m_program; }

    std::string language() const;                          // --lang / system locale
    std::string text(const std::string& scriptText) const; // wizard text with LangStrings expanded

    const pkg::PackageListing& listing() const { return m_listing; }

    const SetupOptions& options() const { return m_options; }

    std::string installDir() const; // explicit choice, else the script's default

    std::string packageCopy() const { return workFile("package.upkg"); } // while this object lives

    const std::string& packageSha256() const { return m_packageSha256; } // of the private copy that was loaded

    // How the package was authenticated: "signature", "manifest" (an embedder's trusted hash) or "" (not at all).
    const std::string& packageTrust() const { return m_packageTrust; }

    void setInstallDir(const std::string& dir) { m_options.instDir = dir; }

    // Custom pages: the wizard stores each page's answers here; fillPageAnswers() adds defaults for unanswered fields
    // (silent runs) and validates everything, so a script cannot start with an unacceptable value.
    void setAnswer(const std::string& var, const std::string& value);
    bool fillPageAnswers(std::string* err);
    bool checkPage(const uds::PageIR& page, std::string* why) const;
    std::string expand(const std::string& scriptText) const; // $INSTDIR etc. as the install would see them now

    // License activation (`Activation` in the script). The wizard checks the key when its page is left; install()
    // checks it first if that has not happened (silent runs). An approved key fills the /out variables and $ACTIVATION.
    const uds::ActivationIR& activation() const { return m_program.activation; }

    bool activationPending() const; // needed and not yet done for the key as it is now
    ActivationClient::Request activationRequest() const;
    // Applies an outcome: true when the install may go ahead (approved, or unreachable with /offline allow).
    bool acceptActivation(const ActivationOutcome& o, std::string* why);

    bool activationFailed() const { return m_activationFailed; } // install() stopped because of it (exit code)

    // `Requires` against this computer (nothing is installed). install() stops before any op when one is unmet and
    // the package has no installer for it; requirementsFailed() then says so (exit code 6).
    std::vector<uds::RequirementStatus> requirements() const;

    // Whether this run installs what the requirement is for
    bool concerns(const uds::RequirementStatus& status) const;
    // Why this computer can't have that part (`Requires ... /section`); empty: it can
    std::string whyNotSection(const std::string& id) const;

    bool requirementsFailed() const { return m_requirementsFailed; }

    std::string activationKey() const;
    // A log line with the license key masked (every log path goes through this).
    std::string redact(const std::string& line) const;

    void setSections(const std::vector<std::string>& ids)
    {
        m_options.sections = ids;
        m_options.sectionsGiven = true;
    }

    std::string licenseText() const; // first `Page license <file>` (read from the payload)
    // Absolute path of a payload file named by the script (WizardIcon / WizardImage), or "" when it is missing or would
    // lead outside the payload.
    std::string payloadFile(const std::string& rel) const;

    // Hooks for the agent: a durable journal (with a persistent backup dir) and the run mode.
    void setJournal(uds::JournalSink* sink, const std::string& backupDir)
    {
        m_sink = sink;
        m_backupDir = backupDir;
    }

    void setMode(const std::string& mode, const std::string& prevVersion)
    {
        m_mode = mode;
        m_prev = prevVersion;
    }

    void setCommitOnSuccess(bool c)
    {
        m_commitOnSuccess = c;
    } // false: keep the journal for a later rollback (updraft-swap)

    // An update of one part of what a setup installed (updraft-swap): the record of a setup that installed more stays,
    // because only that one can uninstall all of it.
    void setPartOfInstallation(bool part) { m_partOfInstallation = part; }

    void setFaults(const uds::FaultInjection& f) { m_faults = f; }

    bool needsElevation() const;         // script asks for admin and this process is not elevated
    bool offersModify() const;           // an AddUninstallEntry with /modify (the record keeps the package)
    static std::string bundledPackage(); // <App>.app/Contents/Resources/setup.upkg, when run from one

    uds::RunResult install(uds::Host* host);
    uds::RunResult uninstall(uds::Host* host);
    // After uninstall() with setCommitOnSuccess(false), once its caller has made it final: the parts that can't be
    // taken back.
    void finishUninstall(uds::Host* host, uds::RunResult* r);

private:
    static bool containsNoCase(const std::vector<std::string>& list, const std::string& s);
    static std::string orNothing(const std::vector<std::string>& l);

    std::string workFile(const std::string& name) const
    {
        return m_work.isValid() ? m_work.path() + "/" + name : std::string();
    }

    static std::vector<std::string> notIn(const std::vector<std::string>& list, const std::vector<std::string>& others);
    static bool refuse(std::string* err, const std::string& why); // always false

    // The steps of load().
    std::function<void(double)> loadStage(double from, double to, const std::string& stage);
    bool useBundledPackage();
    bool copyToWork(const std::string& pkgPath, std::string* err);
    bool checkDigest(const std::string& pkgPath, std::string* err);
    bool authenticate(const std::string& pkgPath, std::string* err);
    bool unpack(const std::string& pkgPath, std::string* err);

    bool useKeptPackage(const std::string& rec, std::string* err);
    void takeRecorded(const std::string& dir, const std::string& logText, const base::Json& state);
    const uds::PageIR* customPage(const std::string& id) const;
    bool applyPageAnswer(const PageAnswer& answer, std::string* err);
    bool fillFields(const uds::PageIR& page, std::string* err);
    bool recordIsOf(const std::string& dir, const std::string& program, const std::string& log, std::string* err) const;
    bool readRecord(const std::string& dir, std::string* programText, std::string* logText, std::string* err) const;
    std::map<std::string, std::string> presetVars() const;
    uds::RunOptions runOptions(uds::Host* host) const;
    std::vector<std::string> missingRequirements() const;
    uds::RunResult checkBeforeInstall(uds::Host* host, LoggingHost* logging);
    uds::RunResult modifySections(uds::Host* host, const uds::RunOptions& options) const;
    void keepEarlierEntries(InstallLog* log) const;

    void writeRecord(const uds::RunOptions& options, uds::RunResult& result);
    bool recordHasMore(const std::string& dir) const; // the record there names a section that this package lacks
    static uds::Undo::List undoOfRecord(const std::string& rec, uds::Journal* journal, uds::RunResult* result);
    base::Json recordedState(const std::string& dir, const std::string& program, const std::string& log) const;
    void keepPackage(const std::string& rec, uds::RunResult* result) const;
    void recordActivation(const std::string& rec, uds::RunResult* result) const;
    const uds::Program& uninstallProgram() const; // the script that removes it: its own, else the installing one
    void deactivateSeat(uds::Host* host, uds::RunResult* r);

    SetupOptions m_options;
    base::ScratchDir m_work;
    std::string m_packageSha256;
    std::string m_packageTrust;
    std::string m_rootKey; // of the publisher's fleet, "" = none known
    std::function<void(double, const std::string&)> m_loadProgress;
    uds::Program m_program;
    uds::Program m_uninstallProgram; // from uninstall.udsc when the package has one
    pkg::PackageListing m_listing;
    std::string m_payloadDir;
    InstallLog m_installedLog;
    std::vector<std::string> m_installedSections;
    std::string m_installedDir;
    uds::JournalSink* m_sink = nullptr;
    std::string m_backupDir;
    std::string m_mode = "install";
    std::string m_prev;
    std::string m_activatedKey;    // the key the server approved (or accepted offline)
    std::string m_activationState; // "online" | "offline"
    bool m_activationFailed = false;
    bool m_requirementsFailed = false;
    bool m_pageAnswersApplied = false;
    bool m_commitOnSuccess = true;
    bool m_partOfInstallation = false;
    uds::FaultInjection m_faults;
};

} // namespace updraft::setup
