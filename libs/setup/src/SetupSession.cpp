#include "updraft/setup/SetupSession.h"

#include "RecordFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Platform.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/package/Package.h"
#include "updraft/package/PackageSignature.h"
#include "updraft/package/Sfx.h"
#include "updraft/setup/Elevation.h"
#include "updraft/setup/LoggingHost.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Journal.h"
#include "updraft/uds/Undo.h"

#include <algorithm>
#include <cstdio>
#include <filesystem>
#include <map>
#include <optional>
#include <set>

namespace updraft::setup
{

using namespace uds;
using base::Fs;
using base::Json;
using base::Text;
namespace fs = std::filesystem;

namespace
{

constexpr const char* kRecordDir = ".updraft";

}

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
    : m_options(std::move(o))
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

    const std::string pkgPath = workFile("package.upkg");

    RecordFile::remove(pkgPath);

    if (m_loadProgress)
    {
        m_loadProgress(0, "Copying the package");
    }

    if (m_options.package.empty() && useBundledPackage())
    {
        return load(err);
    }

    // stages: copy 0-20%, hash 20-35%, unpack 35-100%
    if (!copyToWork(pkgPath, err) || !checkDigest(pkgPath, err))
    {
        return false;
    }

    // Authenticate before extracting: the archive and compression parsers are attack surface.
    return authenticate(pkgPath, err) && unpack(pkgPath, err);
}

std::function<void(double)> SetupSession::loadStage(double from, double to, const std::string& stage)
{
    return [this, from, to, stage](double fraction)
    {
        if (m_loadProgress)
        {
            m_loadProgress(from + (to - from) * std::clamp(fraction, 0.0, 1.0), stage);
        }
    };
}

bool SetupSession::useBundledPackage()
{
    // a macOS setup app (`updraftctl macapp`) carries its package as a resource, inside the signed bundle
    const std::string bundled = bundledPackage();

    if (bundled.empty())
    {
        return false;
    }

    m_options.package = bundled;

    if (m_options.signatureFile.empty() && RecordFile::exists(bundled + ".sig"))
    {
        m_options.signatureFile = bundled + ".sig";
    }

    return true;
}

bool SetupSession::copyToWork(const std::string& pkgPath, std::string* err)
{
    if (!m_options.package.empty())
    {
        if (RecordFile::stream(m_options.package, pkgPath, nullptr, loadStage(0, 0.2, "Copying the package")))
        {
            return true;
        }

        *err = "cannot read " + m_options.package;

        return false;
    }

    const auto copied = pkg::Sfx::copyPackage(base::Process::executablePath(), pkgPath);
    if (!copied.ok())
    {
        *err = copied.error().kind == base::Error::Kind::NotFound
                   ? "no package given (use --package FILE) and none is embedded in this installer"
                   : copied.error().message;

        return false;
    }

    return true;
}

bool SetupSession::checkDigest(const std::string& pkgPath, std::string* err)
{
    base::Sha256 hash;

    if (!RecordFile::stream(pkgPath, {}, &hash, loadStage(0.2, 0.35, "Checking the package")))
    {
        *err = "cannot read " + pkgPath;

        return false;
    }

    m_packageSha256 = base::Crypto::toHex(hash.finish());

    if (!m_options.expectedSha256.empty() && m_packageSha256 != Text::lowerUnicode(m_options.expectedSha256))
    {
        *err =
            "the package's SHA-256 is " + m_packageSha256 + ", expected " + m_options.expectedSha256 + ": refusing it";

        return false;
    }

    return true;
}

bool SetupSession::unpack(const std::string& pkgPath, std::string* err)
{
    const auto report = loadStage(0.35, 1.0, "Unpacking");

    const auto progress = [&](std::int64_t done, std::int64_t total)
    {
        report(total > 0 ? double(done) / double(total) : 0);
    };

    const auto contents = pkg::Package::extract(pkgPath, workFile("pkg"), {}, progress);

    if (!contents.ok())
    {
        *err = contents.error().message;

        return false;
    }

    m_listing = contents->listing;
    m_payloadDir = contents->payloadDir;

    std::string perr;
    const auto program = Program::parse(contents->installScript, &perr);

    if (!program)
    {
        *err = "install script is invalid: " + perr;

        return false;
    }

    m_program = *program;

    if (!m_options.allowForeignTarget && m_program.target != m_listing.info.platform)
    {
        *err = "package is for " + m_listing.info.platform + " but its script targets " + m_program.target;

        return false;
    }

    m_installedLog.clear();

    // keep the uninstall script (if any) so the record can use it
    if (contents->uninstallScript.empty())
    {
        return true;
    }

    if (const auto removal = Program::parse(contents->uninstallScript, &perr))
    {
        m_uninstallProgram = *removal;
    }

    return true;
}

// The trusted manifest hash, else the package signature under the root certificate (none: not checked).
bool SetupSession::authenticate(const std::string& pkgPath, std::string* err)
{
    m_packageTrust.clear();

    if (!SetupOptions::resolveRoot(SetupOptions::builtInRoot(), m_options.root, &m_rootKey, err))
    {
        return false;
    }

    if (!m_options.trustedSha256.empty())
    {
        if (m_packageSha256 != Text::lowerUnicode(m_options.trustedSha256))
        {
            *err = "the package's SHA-256 is " + m_packageSha256 + ", but the approved manifest says " +
                   m_options.trustedSha256 + ": refusing it";

            return false;
        }

        m_packageTrust = "manifest";
        return true;
    }

    if (m_rootKey.empty())
    {
        return true;
    }

    std::string sig;

    if (!m_options.signatureFile.empty() || !m_options.package.empty())
    {
        const std::string sigPath =
            m_options.signatureFile.empty() ? m_options.package + ".sig" : m_options.signatureFile;
        const auto prefix = Fs::readPrefix(sigPath, CarriedProof::kMaxBytes + 1);

        if (!prefix)
        {
            *err = "the package is not approved (no " + sigPath + "): refusing it";

            return false;
        }

        sig = *prefix;
    }
    else
    {
        const auto signature = pkg::Sfx::readSignature(base::Process::executablePath());

        if (!signature.ok())
        {
            *err = signature.error().message;

            return false;
        }

        if (signature->empty())
        {
            *err = "this installer's package is not approved: refusing it";

            return false;
        }

        sig = *signature;
        Fs::writeFileAtomic(pkgPath + ".sig", sig, Fs::Access::Private); // for a wizard that is given the copy
    }

    std::error_code ec;
    const auto size = std::int64_t(fs::file_size(Fs::path(pkgPath), ec));
    const std::string why = pkg::PackageSignature::verify(sig, m_packageSha256, ec ? 0 : size, m_rootKey);
    if (!why.empty())
    {
        *err = "package signature: " + why + ": refusing it";

        return false;
    }

    m_packageTrust = "signature";
    return true;
}

bool SetupSession::readRecord(const std::string& dir, std::string* programText, std::string* logText,
                              std::string* err) const
{
    const std::string rec = RecordFile::join(dir, kRecordDir);
    std::string why;
    const auto content = RecordFile::read(rec + "/program.udsc", &why);
    const auto otherContent = RecordFile::read(rec + "/install-log.json", &why);

    if (Files::guarded() && Files::existsAny(rec) && (!content || !otherContent))
    {
        *err = "the installation record of " + dir + " can't be trusted as an administrator (" + why +
               "). Uninstall it as the person who installed it, or install it again first";

        return false;
    }

    if (!content || !otherContent)
    {
        *err = dir + " has no Updraft installation record";

        return false;
    }

    if (!recordIsOf(dir, *content, *otherContent, err))
    {
        return false;
    }

    *programText = *content;
    *logText = *otherContent;

    return true;
}

// Whoever owns the folder can't change root's record in it, but can put root's record of another product there. So the
// record names its folder and holds the digests of its parts, so that no two records can be mixed.
bool SetupSession::recordIsOf(const std::string& dir, const std::string& program, const std::string& log,
                              std::string* err) const
{
    if (!Files::guarded())
    {
        return true;
    }

    const Json state = RecordFile::readJson(RecordFile::join(dir, kRecordDir) + "/state.json");

    const bool whole = state["program_sha256"].asString() == RecordFile::digest(program) &&
                       state["log_sha256"].asString() == RecordFile::digest(log);
    if (whole && state["dir"].asString() == Fs::cleanPath(Fs::absolutePath(dir)))
    {
        return true;
    }

    *err = "the installation record in " + dir + " belongs to another folder: " +
           (state["dir"].asString().empty() ? std::string("unknown") : state["dir"].asString());

    return false;
}

bool SetupSession::loadInstalled(const std::string& dir, std::string* err)
{
    std::string programText;
    std::string logText;

    return readRecord(dir, &programText, &logText, err) &&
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

    m_program = *program;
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
    const std::string rec = RecordFile::join(clean, kRecordDir);
    std::string programText;
    std::string logText;
    std::string perr;

    if (!readRecord(clean, &programText, &logText, err))
    {
        return false;
    }

    const auto recorded = Program::parse(programText, &perr);

    if (!recorded)
    {
        *err = "installation record is invalid: " + perr;

        return false;
    }

    if (!RecordFile::isFile(rec + "/state.json"))
    {
        *err = clean +
               " was installed by an older setup that did not record its choices; reinstall it to change or repair it";

        return false;
    }

    const Json state = RecordFile::readJson(rec + "/state.json");

    if (m_options.package.empty() && !useKeptPackage(rec, err))
    {
        return false;
    }

    if (!load(err))
    {
        return false;
    }

    if (m_program.product != recorded->product)
    {
        *err = "the package is " + m_program.product + ", but " + clean + " holds " + recorded->product;

        return false;
    }

    takeRecorded(clean, logText, state);

    if (kind == Maintenance::Repair || !m_options.sectionsGiven)
    {
        m_options.sections = m_installedSections; // repair: the same choice; modify: where the user starts
        m_options.sectionsGiven = true;
    }

    m_mode = kind == Maintenance::Repair ? "repair" : "modify";
    m_prev = m_program.version;
    return true;
}

bool SetupSession::useKeptPackage(const std::string& rec, std::string* err)
{
    const std::string kept = rec + "/setup.upkg";

    if (!RecordFile::isFile(kept))
    {
        *err = "this installation keeps no copy of its package; give the package with --package";

        return false;
    }

    // a copy nobody can swap: this one is about to run
    m_options.package = workFile("kept.upkg");
    return Files::copyRootOwned(kept, m_options.package, err);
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

    for (const SectionIR& section : m_program.sections)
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

    return Interpreter::defaultInstallDir(m_program, runOptions(nullptr), &err);
}

std::string SetupSession::licenseText() const
{
    for (const PageIR& p : m_program.pages)
    {
        if (p.type != "license" || p.args.empty())
        {
            continue;
        }

        if (const auto prefix = Fs::readPrefix(RecordFile::join(m_payloadDir, p.args.front()), 1 << 20))
        {
            return Text::readUtf8(*prefix);
        }
    }

    return {};
}

std::string SetupSession::payloadFile(const std::string& rel) const
{
    if (rel.empty() || m_payloadDir.empty())
    {
        return {};
    }

    const std::string root = RecordFile::canonical(m_payloadDir);
    const std::string canon = RecordFile::canonical(RecordFile::join(m_payloadDir, rel));

    return !root.empty() && canon.starts_with(root + "/") && RecordFile::isFile(canon) ? canon : std::string();
}

bool SetupSession::refuse(std::string* err, const std::string& why)
{
    if (err)
    {
        *err = why;
    }

    return false;
}

bool SetupSession::fillPageAnswers(std::string* err)
{
    // /PAGE.id.VAR=value: the page must exist and own the field, and must not contradict --set.
    for (const PageAnswer& answer : m_options.pageAnswers)
    {
        if (!applyPageAnswer(answer, err))
        {
            return false;
        }
    }

    m_pageAnswersApplied = true; // the wizard calls this again at install time, after the user may have changed answers
    m_options.pageAnswers.clear();

    for (const PageIR& page : m_program.pages)
    {
        if (page.type == "custom" && !fillFields(page, err))
        {
            return false;
        }
    }

    for (const PageIR& page : m_program.pages)
    {
        if (page.type != "custom" || page.validate.empty())
        {
            continue;
        }

        if (std::string why; !checkPage(page, &why))
        {
            return refuse(err, "page '" + page.id + "': " + why);
        }
    }

    return true;
}

const PageIR* SetupSession::customPage(const std::string& id) const
{
    const PageIR* found = nullptr;

    for (const PageIR& page : m_program.pages)
    {
        if (page.type == "custom" && Text::equalsIgnoreCase(page.id, id))
        {
            found = &page;
        }
    }

    return found;
}

bool SetupSession::applyPageAnswer(const PageAnswer& answer, std::string* err)
{
    const PageIR* page = customPage(answer.page);

    if (!page)
    {
        return refuse(err, "/PAGE." + answer.page + "." + answer.var + ": the script has no custom page '" +
                               answer.page + "'");
    }

    const auto hasVar = [&](const FieldIR& field)
    {
        return field.var == answer.var;
    };

    if (std::ranges::none_of(page->fields, hasVar))
    {
        return refuse(err,
                      "/PAGE." + page->id + "." + answer.var + ": page '" + page->id + "' has no field " + answer.var);
    }

    const auto given = m_options.vars.find(answer.var);
    if (given != m_options.vars.end() && given->second != answer.value && !m_pageAnswersApplied)
    {
        return refuse(err, answer.var + " is given twice with different values (--set and /PAGE." + page->id + "." +
                               answer.var + ")");
    }

    m_options.vars[answer.var] = answer.value;
    return true;
}

bool SetupSession::fillFields(const PageIR& page, std::string* err)
{
    std::set<std::string> hidden;
    for (const FieldIR& field : page.fields)
    {
        // a field that does not apply (its /if checkbox is off or itself hidden) keeps the script's default,
        // unchecked
        const auto shown = m_options.vars.find(field.showIf);
        if (!field.showIf.empty() &&
            (hidden.contains(field.showIf) || shown == m_options.vars.end() || shown->second != "1"))
        {
            hidden.insert(field.var);
            m_options.vars[field.var] = field.def;
            continue;
        }

        const auto it = m_options.vars.find(field.var);
        const std::string text = it != m_options.vars.end() ? it->second : field.def;
        std::string normalized;

        std::string why;

        // Defaults may still contain $VARS: validate them by their literal text, which is what a user would see.
        if (!validateField(field, text, &normalized, &why))
        {
            return refuse(err, "page '" + page.id + "': \"" + field.label + "\" " + why);
        }

        m_options.vars[field.var] = normalized;
    }

    return true;
}

std::string SetupSession::expand(const std::string& scriptText) const
{
    return Interpreter::expandText(m_program, runOptions(nullptr), scriptText);
}

bool SetupSession::checkPage(const PageIR& page, std::string* why) const
{
    if (page.validate.empty())
    {
        return true;
    }

    const std::string checked = Interpreter::checkPage(m_program, runOptions(nullptr), page.validate);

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

    for (const SectionIR& s : m_program.sections)
    {
        if (scan(s.code))
        {
            return true;
        }
    }

    for (const Function& f : m_program.functions)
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
    return m_program.execLevel == "admin" && !Elevation::isElevated();
}

std::vector<RequirementStatus> SetupSession::requirements() const
{
    return Interpreter::checkRequirements(m_program, runOptions(nullptr));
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
    request.product = m_program.product;
    request.version = m_program.version;
    request.key = activationKey();
    request.platform = m_program.target;
    request.language = language();
    request.rootKey = m_rootKey;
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

// An answer that is still the script's own default is script text ($INSTDIR/data expands); anything the user
// typed or passed is data: '$' is escaped so it can never reference, or break on, a script variable.
std::map<std::string, std::string> SetupSession::presetVars() const
{
    std::map<std::string, std::string> defaults;

    for (const PageIR& page : m_program.pages)
    {
        for (const FieldIR& field : page.fields)
        {
            defaults[field.var] = field.def;
        }
    }

    std::map<std::string, std::string> preset;

    for (const auto& [name, value] : m_options.vars)
    {
        const auto found = defaults.find(name);
        const bool isDefault = found != defaults.end() && found->second == value;

        preset[name] = isDefault ? value : Text::replaceAll(value, "$", "$$");
    }

    return preset;
}

RunOptions SetupSession::runOptions(Host* host) const
{
    RunOptions options;
    options.activation = m_activationState;
    options.system = m_options.system();
    options.payloadDir = m_payloadDir;
    options.instDir = m_options.instDir.empty() ? m_installedDir : m_options.instDir;

    if (m_mode != "uninstall")
    {
        options.presetVars = presetVars();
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

    if (m_program.requirements.empty())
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
    RunResult result = m_mode == "modify" ? modifySections(host, options) : Interpreter::run(m_program, options);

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

    return Interpreter::modify(m_program, m_installedLog, remove, add, options);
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

const Program& SetupSession::uninstallProgram() const
{
    const Program& program = m_uninstallProgram;

    return program.name.empty() && program.sections.empty() && program.functions.empty() ? m_program : program;
}

// The installation record, so `--uninstall DIR` works later. A failure here is reported, not fatal: the product is
// installed, only automatic uninstall is unavailable.
void SetupSession::writeRecord(const RunOptions& options, RunResult& result)
{
    std::string err;
    const std::string dir = Interpreter::defaultInstallDir(m_program, options, &err);

    if (m_partOfInstallation && recordHasMore(dir))
    {
        return;
    }

    const std::string rec = RecordFile::join(dir, kRecordDir);

    // With a journal the record is part of the run: an uncommitted install (updraft-swap) that is rolled back later
    // must get the previous record back too.
    int recordSeq = 0;
    std::optional<Journal> journal;

    if (m_sink)
    {
        journal.emplace(*m_sink, m_backupDir);
        recordSeq = journal->begin("InstallRecord", { rec }, undoOfRecord(rec, &*journal, &result));
    }

    if (journal && recordSeq == 0 && !m_commitOnSuccess)
    {
        result.warnings.push_back("the installation record in " + rec +
                                  " was left as it is: the way back to it could not be written down");
        return;
    }

    const std::string program = recordedProgram();
    const std::string log = InstallLogEntry::toJson(result.installLog).dump();

    if (!Files::makeRootOwnedDir(rec, &err) || !RecordFile::writeAtomic(rec + "/program.udsc", program) ||
        !RecordFile::writeAtomic(rec + "/install-log.json", log))
    {
        result.warnings.push_back("could not write the installation record in " + rec + "; --uninstall will not work");
    }

    if (!RecordFile::writeAtomic(rec + "/state.json", recordedState(dir, program, log).dump()))
    {
        result.warnings.push_back("could not record the installation choices; Modify and Repair will not work");
    }

    keepPackage(rec, &result);
    recordActivation(rec, &result);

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

bool SetupSession::recordHasMore(const std::string& dir) const
{
    std::string programText;
    std::string logText;
    std::string why;

    if (!readRecord(dir, &programText, &logText, &why))
    {
        return false;
    }

    const auto recorded = Program::parse(programText, &why);

    const auto isMissing = [this](const uds::SectionIR& theirs)
    {
        const auto isSame = [&theirs](const uds::SectionIR& ours)
        {
            return ours.id == theirs.id;
        };

        return std::ranges::none_of(m_program.sections, isSame);
    };

    return recorded && std::ranges::any_of(recorded->sections, isMissing);
}

// What puts the record back that is there now, with a backup of each of its files.
Undo::List SetupSession::undoOfRecord(const std::string& rec, Journal* journal, RunResult* result)
{
    Undo::List undo;

    if (!RecordFile::exists(rec))
    {
        undo.push_back(Undo::removeDir(rec)); // applied last (undo runs in reverse)
    }

    for (const char* name : { "program.udsc", "install-log.json", "activation.json", "state.json", "setup.upkg" })
    {
        const std::string path = rec + "/" + name;

        if (!RecordFile::exists(path))
        {
            undo.push_back(Undo::removeFile(path));
            continue;
        }

        const std::string backup = journal->newBackupPath(name);

        std::string why;
        if (!Files::copyFileDurable(path, backup, &why))
        {
            result->warnings.push_back(why);
            continue;
        }

        undo.push_back(Undo::restoreFile(path, backup, Files::modeOf(path)));
    }

    return undo;
}

// What Modify / Repair need later: the sections and the answers (never the license key).
Json SetupSession::recordedState(const std::string& dir, const std::string& program, const std::string& log) const
{
    Json answers = Json::Object{};

    for (const auto& [name, answer] : m_options.vars)
    {
        if (name != activation().keyVar)
        {
            answers.set(name, answer);
        }
    }

    Json sections = Json::Array{};

    for (const std::string& section : selectedSections())
    {
        sections.push(section);
    }

    Json state = Json::Object{};

    state.set("sections", sections)
        .set("answers", answers)
        .set("activation", m_activationState)
        .set("version", m_program.version)
        .set("dir", Fs::cleanPath(Fs::absolutePath(dir)))
        .set("program_sha256", RecordFile::digest(program))
        .set("log_sha256", RecordFile::digest(log));
    return state;
}

// A copy of the package, when the script offers Modify in Add/Remove Programs (the original may be gone by then).
void SetupSession::keepPackage(const std::string& rec, RunResult* result) const
{
    const std::string keptPkg = rec + "/setup.upkg";

    if (!offersModify())
    {
        Files::removeFileOrLink(keptPkg);
        return;
    }

    const std::string src = workFile("package.upkg");

    if (RecordFile::canonical(src) == RecordFile::canonical(keptPkg))
    {
        return;
    }

    if (!Files::copyFile(src, keptPkg, nullptr) || (Files::guarded() && !Files::setMode(keptPkg, 0644)))
    {
        result->warnings.push_back(
            "could not keep a copy of the package; Modify and Repair will need it given with --package");
    }
}

// What uninstall needs to free this computer's seat: the key's hash only, never the key.
void SetupSession::recordActivation(const std::string& rec, RunResult* result) const
{
    const std::string actFile = rec + "/activation.json";

    if (activation().deactivateUrl.empty() || m_activationState != "online")
    {
        Files::removeFileOrLink(actFile); // a reinstall without activation must not free a seat it does not hold
        return;
    }

    Json seat = Json::Object{};

    seat.set("url", activation().deactivateUrl)
        .set("key_sha256", ActivationClient::keyHash(m_activatedKey))
        .set("product", m_program.product)
        .set("root_key", base::Crypto::toBase64(m_rootKey))
        .set("timeout", activation().timeoutSec);

    if (!RecordFile::writeAtomic(actFile, seat.dump()))
    {
        result->warnings.push_back("could not record the activation; uninstall will not free this computer's seat");
    }
}

// After a successful uninstall: tell the activation server this computer no longer uses a seat. Best effort:
// the product is gone either way, so a failure is a warning.
void SetupSession::deactivateSeat(Host* host, RunResult* r)
{
    const std::string path = RecordFile::join(RecordFile::join(m_installedDir, kRecordDir), "activation.json");

    if (!RecordFile::isFile(path))
    {
        return;
    }

    const Json json = RecordFile::readJson(path);
    ActivationClient::Request request;
    request.deactivate = true;
    request.url = json["url"].asString();
    request.keySha256 = json["key_sha256"].asString();
    request.product = json["product"].asString();

    if (!json["root_key"].asString().empty())
    {
        request.rootKey =
            base::Crypto::fromBase64(json["root_key"].asString(), base::Crypto::kPublicKeyBytes).value_or("damaged");
    }

    const Json& timeout = json["timeout"];
    const bool whole = timeout.isNumber() && timeout.asNumber() == double(timeout.asInt());

    request.timeoutSec = int(std::clamp<std::int64_t>(whole ? timeout.asInt() : 20, 1, 120));

    if (request.url.empty() || request.keySha256.empty())
    {
        return;
    }

    const auto url = base::Url::parse(request.url);
    if (host)
    {
        host->detail("Activation: freeing this computer's seat with " + (url ? url->host() : std::string()));
    }

    const ActivationOutcome outcome = ActivationClient::run(request);
    if (outcome.status == ActivationOutcome::Approved)
    {
        if (host)
        {
            host->detail("Activation: seat freed");
        }
    }
    else
    {
        r->warnings.push_back("could not free this computer's license seat: " + outcome.message);
    }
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
    RunResult result = Interpreter::uninstall(m_program, m_installedLog, options);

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
    deactivateSeat(host, r);
    Files::removeTree(RecordFile::join(m_installedDir, kRecordDir), nullptr); // our own record only
    Files::removeEmptyDir(m_installedDir);                                    // only if now empty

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
    return m_program.expandLangText(scriptText, language());
}

} // namespace updraft::setup
