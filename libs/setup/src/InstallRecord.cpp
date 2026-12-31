#include "InstallRecord.h"

#include "RecordFile.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/setup/ActivationClient.h"
#include "updraft/uds/Files.h"

#include <algorithm>

namespace updraft::setup
{

using namespace uds;
using base::Fs;
using base::Json;

InstallRecord::InstallRecord(const std::string& dir)
    : m_dir(dir),
      m_folder(RecordFile::join(dir, ".updraft"))
{}

bool InstallRecord::read(std::string* programText, std::string* logText, std::string* err) const
{
    std::string why;
    const auto content = RecordFile::read(m_folder + "/program.udsc", &why);
    const auto otherContent = RecordFile::read(m_folder + "/install-log.json", &why);

    if (Files::guarded() && Files::existsAny(m_folder) && (!content || !otherContent))
    {
        *err = "the installation record of " + m_dir + " can't be trusted as an administrator (" + why +
               "). Uninstall it as the person who installed it, or install it again first";

        return false;
    }

    if (!content || !otherContent)
    {
        *err = m_dir + " has no Updraft installation record";

        return false;
    }

    if (!isOf(*content, *otherContent, err))
    {
        return false;
    }

    *programText = *content;
    *logText = *otherContent;

    return true;
}

// Whoever owns the folder can't change root's record in it, but can put root's record of another product there. So the
// record names its folder and holds the digests of its parts, so that no two records can be mixed.
bool InstallRecord::isOf(const std::string& program, const std::string& log, std::string* err) const
{
    if (!Files::guarded())
    {
        return true;
    }

    const Json known = state();

    const bool whole = known["program_sha256"].asString() == RecordFile::digest(program) &&
                       known["log_sha256"].asString() == RecordFile::digest(log);
    if (whole && known["dir"].asString() == Fs::cleanPath(Fs::absolutePath(m_dir)))
    {
        return true;
    }

    *err = "the installation record in " + m_dir + " belongs to another folder: " +
           (known["dir"].asString().empty() ? std::string("unknown") : known["dir"].asString());

    return false;
}

Json InstallRecord::state() const
{
    return RecordFile::readJson(m_folder + "/state.json");
}

bool InstallRecord::hasState() const
{
    return RecordFile::isFile(m_folder + "/state.json");
}

bool InstallRecord::copyKeptPackage(const std::string& to, std::string* err) const
{
    const std::string kept = m_folder + "/setup.upkg";

    if (!RecordFile::isFile(kept))
    {
        *err = "this installation keeps no copy of its package; give the package with --package";

        return false;
    }

    return Files::copyRootOwned(kept, to, err);
}

bool InstallRecord::hasMoreThan(const uds::Program& program) const
{
    std::string programText;
    std::string logText;
    std::string why;

    if (!read(&programText, &logText, &why))
    {
        return false;
    }

    const auto recorded = Program::parse(programText, &why);

    const auto isMissing = [&program](const uds::SectionIR& theirs)
    {
        const auto isSame = [&theirs](const uds::SectionIR& ours)
        {
            return ours.id == theirs.id;
        };

        return std::ranges::none_of(program.sections, isSame);
    };

    return recorded && std::ranges::any_of(recorded->sections, isMissing);
}

// What puts the record back that is there now, with a backup of each of its files.
Undo::List InstallRecord::undo(Journal* journal, RunResult* result) const
{
    Undo::List all;

    if (!RecordFile::exists(m_folder))
    {
        all.push_back(Undo::removeDir(m_folder)); // applied last (undo runs in reverse)
    }

    for (const char* name : { "program.udsc", "install-log.json", "activation.json", "state.json", "setup.upkg" })
    {
        const std::string path = m_folder + "/" + name;

        if (!RecordFile::exists(path))
        {
            all.push_back(Undo::removeFile(path));
            continue;
        }

        const std::string backup = journal->newBackupPath(name);

        std::string why;
        if (!Files::copyFileDurable(path, backup, &why))
        {
            result->warnings.push_back(why);
            continue;
        }

        all.push_back(Undo::restoreFile(path, backup, Files::modeOf(path)));
    }

    return all;
}

void InstallRecord::write(const Content& content, RunResult* result) const
{
    std::string err;
    const std::string program = content.package.uninstallProgram().dump();
    const std::string log = InstallLogEntry::toJson(content.log).dump();

    if (!Files::makeRootOwnedDir(m_folder, &err) || !RecordFile::writeAtomic(m_folder + "/program.udsc", program) ||
        !RecordFile::writeAtomic(m_folder + "/install-log.json", log))
    {
        result->warnings.push_back("could not write the installation record in " + m_folder +
                                   "; --uninstall will not work");
    }

    if (!RecordFile::writeAtomic(m_folder + "/state.json", stateOf(content, program, log).dump()))
    {
        result->warnings.push_back("could not record the installation choices; Modify and Repair will not work");
    }

    keepPackage(content.packageToKeep, result);
    writeSeat(content, result);
}

// What Modify / Repair need later: the sections and the answers (never the license key).
Json InstallRecord::stateOf(const Content& content, const std::string& program, const std::string& log) const
{
    Json state = Json::Object{};

    state.set("sections", content.sections)
        .set("answers", content.answers)
        .set("activation", content.activation)
        .set("version", content.package.program.version)
        .set("dir", Fs::cleanPath(Fs::absolutePath(m_dir)))
        .set("program_sha256", RecordFile::digest(program))
        .set("log_sha256", RecordFile::digest(log));
    return state;
}

// A copy of the package, when the script offers Modify in Add/Remove Programs (the original may be gone by then).
void InstallRecord::keepPackage(const std::string& package, RunResult* result) const
{
    const std::string keptPkg = m_folder + "/setup.upkg";

    if (package.empty())
    {
        Files::removeFileOrLink(keptPkg);
        return;
    }

    if (RecordFile::canonical(package) == RecordFile::canonical(keptPkg))
    {
        return;
    }

    if (!Files::copyFile(package, keptPkg, nullptr) || (Files::guarded() && !Files::setMode(keptPkg, 0644)))
    {
        result->warnings.push_back(
            "could not keep a copy of the package; Modify and Repair will need it given with --package");
    }
}

// What uninstall needs to free this computer's seat: the key's hash only, never the key.
void InstallRecord::writeSeat(const Content& content, RunResult* result) const
{
    const ActivationIR& activation = content.package.program.activation;
    const std::string actFile = m_folder + "/activation.json";

    if (activation.deactivateUrl.empty() || content.activation != "online")
    {
        Files::removeFileOrLink(actFile); // a reinstall without activation must not free a seat it does not hold
        return;
    }

    Json seat = Json::Object{};

    seat.set("url", activation.deactivateUrl)
        .set("key_sha256", ActivationClient::keyHash(content.activatedKey))
        .set("product", content.package.program.product)
        .set("root_key", base::Crypto::toBase64(content.package.rootKey))
        .set("timeout", activation.timeoutSec);

    if (!RecordFile::writeAtomic(actFile, seat.dump()))
    {
        result->warnings.push_back("could not record the activation; uninstall will not free this computer's seat");
    }
}

// After a successful uninstall: tell the activation server this computer no longer uses a seat. Best effort:
// the product is gone either way, so a failure is a warning.
void InstallRecord::freeSeat(Host* host, RunResult* r) const
{
    const std::string path = RecordFile::join(m_folder, "activation.json");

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

void InstallRecord::remove() const
{
    Files::removeTree(m_folder, nullptr);
}

} // namespace updraft::setup
