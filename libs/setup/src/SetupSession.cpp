#include "updraft/setup/SetupSession.h"

#include "InstallRecord.h"
#include "PackageLoad.h"
#include "PageAnswers.h"
#include "RecordFile.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/setup/Elevation.h"
#include "updraft/setup/LoggingHost.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/Undo.h"

#include <algorithm>
#include <map>
#include <memory>
#include <optional>
#include <set>

namespace updraft::setup
{

using namespace uds;
using base::Fs;
using base::Json;
using base::Text;

bool SetupSession::containsNoCase(const std::vector<std::string>& list, const std::string& s)
{
    const auto matches = [&](const std::string& x)
    {
        return Text::equalsIgnoreCase(x, s);
    };

    return std::ranges::any_of(list, matches);
}

std::string SetupSession::orNothing(const std::vector<std::string>& l)
{
    return l.empty() ? std::string("nothing") : Text::join(l, ", ");
}

SetupSession::SetupSession(SetupOptions o)
    : m_options(std::move(o)),
      m_answers(std::make_unique<PageAnswers>(m_package.program, m_options))
{}

SetupSession::~SetupSession() = default;

void SetupSession::setAnswer(const std::string& var, const std::string& value)
{
    m_options.vars[Text::upperUnicode(var)] = value;
}

bool SetupSession::load(std::string* err)
{
    if (!m_work.isValid())
    {
        *err = "cannot create a temporary folder";

        return false;
    }

    if (!PackageLoad(m_options, m_work.path(), m_package, m_loadProgress).run(err))
    {
        return false;
    }

    m_installedLog.clear();
    return true;
}

bool SetupSession::loadInstalled(const std::string& dir, std::string* err)
{
    std::string programText;
    std::string logText;

    return InstallRecord(dir).read(&programText, &logText, err) &&
           loadRecorded(dir, programText, RecordFile::logFromText(logText), err);
}

bool SetupSession::loadRecorded(const std::string& dir, const std::string& programText, InstallLog log,
                                std::string* err)
{
    std::string why;
    const auto program = Program::parse(programText, &why);

    if (!program)
    {
        *err = "installation record is invalid: " + why;

        return false;
    }

    m_package.program = *program;
    m_installedLog = std::move(log);
    m_installedDir = Fs::cleanPath(dir);
    return true;
}

std::string SetupSession::bundledPackage()
{
#ifdef __APPLE__
    const std::string dir = base::Process::executableDir();
    const std::string clean = Fs::cleanPath(dir + "/../Resources/setup.upkg");
    if (dir.ends_with(".app/Contents/MacOS") && RecordFile::isFile(clean))
    {
        return clean;
    }
#endif

    return {};
}

bool SetupSession::loadForMaintenance(const std::string& dir, Maintenance kind, std::string* err)
{
    const std::string clean = Fs::cleanPath(dir);
    const InstallRecord record(clean);
    std::string programText;
    std::string logText;
    std::string perr;

    if (!record.read(&programText, &logText, err))
    {
        return false;
    }

    const auto recorded = Program::parse(programText, &perr);

    if (!recorded)
    {
        *err = "installation record is invalid: " + perr;

        return false;
    }

    if (!record.hasState())
    {
        *err = clean +
               " was installed by an older setup that did not record its choices; reinstall it to change or repair it";

        return false;
    }

    const Json state = record.state();

    if (m_options.package.empty())
    {
        // a copy nobody can swap: this one is about to run
        const std::string kept = workFile("kept.upkg");

        if (!record.copyKeptPackage(kept, err))
        {
            return false;
        }

        m_options.package = kept;
    }

    if (!load(err))
    {
        return false;
    }

    if (m_package.program.product != recorded->product)
    {
        *err = "the package is " + m_package.program.product + ", but " + clean + " holds " + recorded->product;

        return false;
    }

    takeRecorded(clean, logText, state);

    if (kind == Maintenance::Repair || !m_options.sectionsGiven)
    {
        m_options.sections = m_installedSections; // repair: the same choice; modify: where the user starts
        m_options.sectionsGiven = true;
    }

    m_mode = kind == Maintenance::Repair ? "repair" : "modify";
    m_prev = m_package.program.version;
    return true;
}

void SetupSession::takeRecorded(const std::string& dir, const std::string& logText, const Json& state)
{
    const InstallLog recordedLog = RecordFile::logFromText(logText);

    m_installedLog.insert(m_installedLog.end(), recordedLog.begin(), recordedLog.end());
    m_installedDir = dir;
    m_options.instDir = dir;

    for (const Json& section : state["sections"].array())
    {
        m_installedSections.push_back(section.asString());
    }

    for (const auto& [name, answer] : state["answers"].object())
    {
        m_options.vars.try_emplace(name, answer.asString());
    }

    m_activationState = state["activation"].asString();
}

std::vector<std::string> SetupSession::selectedSections() const
{
    std::vector<std::string> keys;

    for (const SectionIR& section : m_package.program.sections)
    {
        const bool byDefault = section.required || (!m_options.sectionsGiven && !section.optional);
        if (byDefault || containsNoCase(m_options.sections, section.id) ||
            containsNoCase(m_options.sections, section.name))
        {
            keys.push_back(section.id.empty() ? section.name : section.id);
        }
    }

    return keys;
}

std::string SetupSession::installDir() const
{
    if (!m_options.instDir.empty())
    {
        return m_options.instDir;
    }

    if (!m_installedDir.empty())
    {
        return m_installedDir;
    }

    std::string err;

    return Interpreter::defaultInstallDir(m_package.program, runOptions(nullptr), &err);
}

std::string SetupSession::licenseText() const
{
    for (const PageIR& p : m_package.program.pages)
    {
        if (p.type != "license" || p.args.empty())
        {
            continue;
        }

        if (const auto prefix = Fs::readPrefix(RecordFile::join(m_package.payloadDir, p.args.front()), 1 << 20))
        {
            return Text::readUtf8(*prefix);
        }
    }

    return {};
}

std::string SetupSession::payloadFile(const std::string& rel) const
{
    if (rel.empty() || m_package.payloadDir.empty())
    {
        return {};
    }

    const std::string root = RecordFile::canonical(m_package.payloadDir);
    const std::string canon = RecordFile::canonical(RecordFile::join(m_package.payloadDir, rel));

    return !root.empty() && canon.starts_with(root + "/") && RecordFile::isFile(canon) ? canon : std::string();
}

bool SetupSession::fillPageAnswers(std::string* err)
{
    const auto check = [this](const PageIR& page, std::string* why)
    {
        return checkPage(page, why);
    };

    return m_answers->fill(check, err);
}

std::string SetupSession::expand(const std::string& scriptText) const
{
    return Interpreter::expandText(m_package.program, runOptions(nullptr), scriptText);
}

bool SetupSession::checkPage(const PageIR& page, std::string* why) const
{
    if (page.validate.empty())
    {
        return true;
    }

    const std::string checked = Interpreter::checkPage(m_package.program, runOptions(nullptr), page.validate);

    if (checked.empty())
    {
        return true;
    }

    if (why)
    {
        *why = checked;
    }

    return false;
}

bool SetupSession::offersModify() const
{
    auto scan = [](const std::vector<Instr>& code)
    {
        const auto matches = [](const Instr& i)
        {
            return i.op == "AddUninstallEntry" && i.flags.contains("modify");
        };

        return std::any_of(code.cbegin(), code.cend(), matches);
    };

    for (const SectionIR& s : m_package.program.sections)
    {
        if (scan(s.code))
        {
            return true;
        }
    }

    for (const Function& f : m_package.program.functions)
    {
        if (scan(f.code))
        {
            return true;
        }
    }

    return false;
}

bool SetupSession::needsElevation() const
{
    return m_package.program.execLevel == "admin" && !Elevation::isElevated();
}

std::vector<RequirementStatus> SetupSession::requirements() const
{
    return Interpreter::checkRequirements(m_package.program, runOptions(nullptr));
}

std::string SetupSession::activationKey() const
{
    const auto it = m_options.vars.find(activation().keyVar);

    return it == m_options.vars.end() ? std::string() : Text::trimmedUnicode(it->second);
}

bool SetupSession::activationPending() const
{
    return activation().enabled() && m_mode == "install" &&
           (m_activatedKey.empty() || m_activatedKey != activationKey());
}

ActivationClient::Request SetupSession::activationRequest() const
{
    ActivationClient::Request request;
    const uds::ActivationIR& activationIR = activation();
    request.url = activationIR.url;
    request.product = m_package.program.product;
    request.version = m_package.program.version;
    request.key = activationKey();
    request.platform = m_package.program.target;
    request.language = language();
    request.rootKey = m_package.rootKey;
    request.outVars = activationIR.outVars;
    request.timeoutSec = activationIR.timeoutSec;

    return request;
}

bool SetupSession::acceptActivation(const ActivationOutcome& o, std::string* why)
{
    const uds::ActivationIR& activationIR = activation();

    // the server's values replace anything given for these variables (--set cannot pose as the server)
    for (const std::string& s : activationIR.outVars)
    {
        const auto it = o.values.find(s);

        m_options.vars[s] = it == o.values.end() ? std::string() : it->second;
    }

    const bool offline = o.status == ActivationOutcome::Unreachable && activationIR.offlineAllowed;
    if (o.status == ActivationOutcome::Approved || offline)
    {
        m_activatedKey = activationKey();
        m_activationState = offline ? "offline" : "online";
        return true;
    }

    m_activatedKey.clear();
    m_activationState.clear();

    if (why)
    {
        *why = o.message;
    }

    return false;
}

std::string SetupSession::redact(const std::string& line) const
{
    const std::string key = activation().enabled() ? activationKey() : std::string();

    if (Text::utf16Length(key) < 4 || !Text::contains(line, key))
    {
        return line;
    }

    return Text::replaceAll(line, key, ActivationClient::maskKey(key));
}

RunOptions SetupSession::runOptions(Host* host) const
{
    RunOptions options;
    options.activation = m_activationState;
    options.system = m_options.system();
    options.payloadDir = m_package.payloadDir;
    options.instDir = m_options.instDir.empty() ? m_installedDir : m_options.instDir;

    if (m_mode != "uninstall")
    {
        options.presetVars = m_answers->preset();
    }

    options.language = language();
    options.fault = m_faults;
    options.fault.busyPaths.insert(options.fault.busyPaths.end(), m_options.busyPaths.begin(),
                                   m_options.busyPaths.end());
    options.commitOnSuccess = m_commitOnSuccess;
    options.selectedSections = m_options.sections;
    options.selectionGiven = m_options.sectionsGiven;
    options.dryRun = m_options.dryRun;
    options.silent = m_options.silent;
    options.allowForeignTarget = m_options.allowForeignTarget;
    options.host = host;
    options.mode = m_mode;
    options.prevVersion = m_prev;
    options.journalSink = m_sink;
    options.backupDir = m_sink ? m_backupDir : workFile("backup");
    return options;
}

// A requirement of one part counts only where that part is installed.
bool SetupSession::concerns(const RequirementStatus& status) const
{
    return status.section.empty() || containsNoCase(selectedSections(), status.section);
}

std::string SetupSession::whyNotSection(const std::string& id) const
{
    for (const RequirementStatus& status : requirements())
    {
        if (!id.empty() && !status.met && !status.willInstall && Text::equalsIgnoreCase(status.section, id))
        {
            return status.message;
        }
    }

    return {};
}

std::vector<std::string> SetupSession::missingRequirements() const
{
    std::vector<std::string> missing;

    if (m_package.program.requirements.empty())
    {
        return missing;
    }

    for (const RequirementStatus& status : requirements())
    {
        if (!status.met && !status.willInstall && concerns(status))
        {
            missing.push_back(status.message);
        }
    }

    return missing;
}

// Page answers, requirements and the license, before any op: a failure is returned as the run's result.
RunResult SetupSession::checkBeforeInstall(Host* host, LoggingHost* logging)
{
    RunResult result;

    if (std::string pageErr; !fillPageAnswers(&pageErr))
    {
        result.error = pageErr;
        return result;
    }

    m_activationFailed = false;
    m_requirementsFailed = false;

    if (const std::vector<std::string> missing = missingRequirements(); !missing.empty())
    {
        // before the license check: a computer that cannot run the program installs nothing
        m_requirementsFailed = true;
        result.error = "requirements not met: " + Text::join(missing, " ");

        if (logging)
        {
            logging->finished(result, false);
        }

        return result;
    }

    if (!activationPending() || m_options.dryRun)
    {
        result.ok = true;
        return result;
    }

    // silent runs (the wizard has done this on the license page): nothing is installed without an approved key
    const auto url = base::Url::parse(activation().url);
    if (host)
    {
        host->detail("Activation: checking license " + ActivationClient::maskKey(activationKey()) + " with " +
                     (url ? url->host() : std::string()));
    }

    const ActivationOutcome outcome = ActivationClient::run(activationRequest());
    if (std::string why; !acceptActivation(outcome, &why))
    {
        m_activationFailed = true;
        result.error = "license activation failed: " + why;

        if (logging)
        {
            logging->finished(result, false);
        }

        return result;
    }

    if (host)
    {
        host->detail(m_activationState == "offline"
                         ? "Activation: server unreachable; installing without activation (/offline allow)"
                         : "Activation: approved");
    }

    result.ok = true;
    return result;
}

RunResult SetupSession::install(Host* host)
{
    std::unique_ptr<LoggingHost> logging;

    if (!m_options.logFile.empty())
    {
        const auto redactLine = [this](const std::string& line)
        {
            return redact(line);
        };

        logging = std::make_unique<LoggingHost>(host, m_options.logFile, redactLine);
        host = logging.get();
    }

    if (RunResult pre = checkBeforeInstall(host, logging.get()); !pre.ok)
    {
        return pre;
    }

    RunOptions options = runOptions(host);
    RunResult result =
        m_mode == "modify" ? modifySections(host, options) : Interpreter::run(m_package.program, options);

    if (logging)
    {
        logging->finished(result, false);
    }

    if (!result.ok || m_options.dryRun)
    {
        return result;
    }

    if (m_mode == "repair")
    {
        keepEarlierEntries(&result.installLog);
    }

    writeRecord(options, result);
    return result;
}

std::vector<std::string> SetupSession::notIn(const std::vector<std::string>& list,
                                             const std::vector<std::string>& others)
{
    std::vector<std::string> left;

    for (const std::string& one : list)
    {
        if (!containsNoCase(others, one))
        {
            left.push_back(one);
        }
    }

    return left;
}

RunResult SetupSession::modifySections(Host* host, const RunOptions& options) const
{
    const std::vector<std::string> now = selectedSections();
    const std::vector<std::string> remove = notIn(m_installedSections, now);
    const std::vector<std::string> add = notIn(now, m_installedSections);

    if (host)
    {
        host->detail(remove.empty() && add.empty()
                         ? std::string("Nothing to change")
                         : "Modify: adding " + orNothing(add) + "; removing " + orNothing(remove));
    }

    return Interpreter::modify(m_package.program, m_installedLog, remove, add, options);
}

// Ops log only what they create, and a repair finds most things in place: keep what the installation had,
// with this run's entries replacing those for the same target.
void SetupSession::keepEarlierEntries(InstallLog* log) const
{
    InstallLog merged;
    std::set<std::pair<std::string, std::string>> fresh;

    for (const InstallLogEntry& entry : *log)
    {
        fresh.insert({ entry.kind, entry.target });
    }

    for (const InstallLogEntry& entry : m_installedLog)
    {
        if (!fresh.contains({ entry.kind, entry.target }))
        {
            merged.push_back(entry);
        }
    }

    merged.insert(merged.end(), log->begin(), log->end());

    *log = std::move(merged);
}

// The installation record, so `--uninstall DIR` works later. A failure here is reported, not fatal: the product is
// installed, only automatic uninstall is unavailable.
void SetupSession::writeRecord(const RunOptions& options, RunResult& result)
{
    std::string err;
    const std::string dir = Interpreter::defaultInstallDir(m_package.program, options, &err);

    const InstallRecord record(dir);

    if (m_partOfInstallation && record.hasMoreThan(m_package.program))
    {
        return;
    }

    // With a journal the record is part of the run: an uncommitted install (updraft-swap) that is rolled back later
    // must get the previous record back too.
    int recordSeq = 0;
    std::optional<Journal> journal;

    if (m_sink)
    {
        journal.emplace(*m_sink, m_backupDir);
        recordSeq = journal->begin("InstallRecord", { record.folder() }, record.undo(&*journal, &result));
    }

    if (journal && recordSeq == 0 && !m_commitOnSuccess)
    {
        result.warnings.push_back("the installation record in " + record.folder() +
                                  " was left as it is: the way back to it could not be written down");
        return;
    }

    const InstallRecord::Content content
    {
        m_package,
        result.installLog,
        recordedSections(),
        recordedAnswers(),
        m_activationState,
        m_activatedKey,
        offersModify() ? packageCopy() : std::string()
    };

    record.write(content, &result);

    if (!journal)
    {
        return;
    }

    journal->markDone(recordSeq);

    if (m_commitOnSuccess)
    {
        journal->commit();
    }
}

// Never the license key.
Json SetupSession::recordedAnswers() const
{
    Json answers = Json::Object{};

    for (const auto& [name, answer] : m_options.vars)
    {
        if (name != activation().keyVar)
        {
            answers.set(name, answer);
        }
    }

    return answers;
}

Json SetupSession::recordedSections() const
{
    Json sections = Json::Array{};

    for (const std::string& section : selectedSections())
    {
        sections.push(section);
    }

    return sections;
}

RunResult SetupSession::uninstall(Host* host)
{
    std::unique_ptr<LoggingHost> logging;

    if (!m_options.logFile.empty())
    {
        logging = std::make_unique<LoggingHost>(host, m_options.logFile);
        host = logging.get();
    }

    RunOptions options = runOptions(host);
    options.instDir = m_installedDir;
    RunResult result = Interpreter::uninstall(m_package.program, m_installedLog, options);

    if (result.ok && !m_options.dryRun && m_commitOnSuccess)
    {
        finishUninstall(host, &result);
    }

    if (logging)
    {
        logging->finished(result, true);
    }

    return result;
}

void SetupSession::finishUninstall(Host* host, RunResult* r)
{
    const InstallRecord record(m_installedDir);

    record.freeSeat(host, r);
    record.remove();
    Files::removeEmptyDir(m_installedDir); // only if now empty

    const bool later = Fs::existsAny(m_installedDir) && uds::Files::onlyParkedFiles(m_installedDir);

    if (later)
    {
        uds::Files::deleteAtReboot(m_installedDir);
    }

    if (!later && Fs::existsAny(m_installedDir))
    {
        return;
    }

    // the runtime saw our record in the folder and reported it as left in place
    const auto matches = [&](const std::string& w)
    {
        return w.starts_with("left " + Fs::cleanPath(m_installedDir) + " in place");
    };

    std::erase_if(r->warnings, matches);
}

std::string SetupSession::language() const
{
    return m_options.language.empty() ? base::Platform::localeName() : m_options.language;
}

std::string SetupSession::text(const std::string& scriptText) const
{
    return m_package.program.expandLangText(scriptText, language());
}

} // namespace updraft::setup
