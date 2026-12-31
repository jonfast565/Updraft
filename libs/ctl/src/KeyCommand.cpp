#include "KeyCommand.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet/ApprovedBy.h"
#include "updraft/fleet/Approver.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyBackup.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/keys/RecoveryCode.h"
#include "updraft/model/KeyFingerprint.h"

#include <iostream>
#include <set>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::fleet::KeyFingerprint;
using updraft::keys::KeyRing;
using updraft::keys::SavedKey;
using updraft::keys::ApprovalKey;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;
constexpr std::size_t kShortestId = 8;
const char* const kUsageText =
    "usage: updraftctl key import FILE                            save your approval key on this computer; the file stays as it is\n"
    "       updraftctl key show [--json]                          which are saved (never the key itself)\n"
    "       updraftctl key remove FINGERPRINT --yes               forget one\n"
    "       updraftctl key github [--api URL] [--forget]          save the GitHub token that publishing uses; it is asked for\n"
    "       updraftctl key backup FILE                            all of them in one file that only a recovery code opens\n"
    "       updraftctl key restore FILE                           take keys back from a backup\n"
    "Make a key and ask for its certificate: updraftctl cert request ID\n";

}

int KeyCommand::run(const std::vector<std::string>& args)
{
    return run(args, { KeyRing::shared(), std::cout, std::cerr, updraft::base::SecretPrompt::read });
}

int KeyCommand::run(const std::vector<std::string>& args, const World& w)
{
    updraft::base::CommandLine line("updraftctl key", "The approval keys saved on this computer");

    line.add({ "json", "", "show: machine-readable output", "" })
        .add({ "yes", "", "remove: I have another copy, or do not need it", "" })
        .add({ "api", "url", "github: GitHub Enterprise's API address", "https://api.github.com" })
        .add({ "forget", "", "github: remove the saved token", "" })
        .positionals(1, 2, "import|show|remove|backup|restore|github [FILE|FINGERPRINT]");

    std::string why;
    if (!line.parse(args, &why))
    {
        w.err << "error: " << why << "\n" << kUsageText;
        return kUsage;
    }

    if (line.helpRequested())
    {
        w.out << kUsageText;
        return kOk;
    }

    const std::string verb = line.positional()[0];
    const std::string what = line.positional().size() > 1 ? line.positional()[1] : std::string();

    if (verb == "import" && !what.empty())
    {
        return import(what, w);
    }

    if (verb == "backup" && !what.empty())
    {
        return backup(what, w);
    }

    if (verb == "restore" && !what.empty())
    {
        return restore(what, w);
    }

    if (verb == "show" && what.empty())
    {
        return show(line.isSet("json"), w);
    }

    if (verb == "github" && what.empty())
    {
        return github(line.value("api"), line.isSet("forget"), w);
    }

    if (verb == "remove" && !what.empty())
    {
        return remove(what, line.isSet("yes"), w);
    }

    w.err << kUsageText;
    return kUsage;
}

int KeyCommand::import(const std::string& file, const World& w)
{
    if (!w.ring.lasting())
    {
        w.err << "error: this computer has no secret store, so the key would be gone when this command ends\n";
        return kFail;
    }

    const auto key = ApprovalKey::load(updraft::keys::KeyRef::file(file));

    if (!key.ok())
    {
        w.err << "error: " << key.error << "\n";
        return kFail;
    }

    std::string why;
    if (!w.ring.add(key.key, &why))
    {
        w.err << "error: " << why << "\n";
        return kFail;
    }

    w.out
        << "saved in " << w.ring.where() << ": " << KeyFingerprint::of(ApprovalKey::publicKeyOf(key.key)) << "\n"
        << "the file is unchanged. Move it somewhere safe and offline, or delete it: a new key needs only a new certificate.\n";
    return kOk;
}

int KeyCommand::backup(const std::string& file, const World& w)
{
    using updraft::keys::RecoveryCode;

    if (w.ring.all().empty())
    {
        w.err << "error: no approval key is saved on this computer\n";
        return kFail;
    }

    std::string why;
    const std::string code = RecoveryCode::make();

    w.err << "Your recovery code. Write it down; it is not shown again:\n\n    " << code << "\n\n";

    const auto typed = w.ask("Type it again", &why);

    if (!typed)
    {
        w.err << "error: " << why << "\n";
        return kFail;
    }

    if (RecoveryCode::read(*typed) != code)
    {
        w.err << "error: that is not the code; nothing was written\n";
        return kFail;
    }

    if (why = updraft::keys::KeyBackup::write(w.ring, RecoveryCode::publicKey(code), file); !why.empty())
    {
        w.err << "error: " << why << "\n";
        return kFail;
    }

    w.out << "wrote " << file << "; only the recovery code opens it\n";
    return kOk;
}

int KeyCommand::restore(const std::string& file, const World& w)
{
    if (!w.ring.lasting())
    {
        w.err << "error: this computer has no secret store\n";
        return kFail;
    }

    std::string why;
    const auto code = w.ask("Recovery code", &why);
    const auto entries = code ? updraft::keys::KeyBackup::open(file, *code, &why) : std::nullopt;
    const auto added = entries ? w.ring.restore(*entries, &why) : std::nullopt;

    if (!added)
    {
        w.err << "error: " << why << "\n";
        return kFail;
    }

    w.out << "restored " << *added << " key(s)\n";
    return kOk;
}

int KeyCommand::github(const std::string& api, bool forget, const World& w)
{
    std::string why;

    if (forget)
    {
        if (!w.ring.removeGithubToken(api, &why))
        {
            w.err << "error: " << why << "\n";
            return kFail;
        }

        w.out << "removed\n";
        return kOk;
    }

    if (!w.ring.lasting())
    {
        w.err << "error: this computer has no secret store; set GITHUB_TOKEN instead\n";
        return kFail;
    }

    const auto token = w.ask("GitHub token for " + api, &why);
    if (!token || !w.ring.saveGithubToken(api, *token, &why))
    {
        w.err << "error: " << why << "\n";
        return kFail;
    }

    w.out << "saved in " << w.ring.where() << " for " << api << "\n";
    return kOk;
}

int KeyCommand::show(bool json, const World& w)
{
    std::string problem;
    const auto keys = w.ring.all(&problem);

    if (!problem.empty())
    {
        w.err << "error: " << problem << "\n";
        return kFail;
    }

    Json list = Json::Array{};

    for (const SavedKey& k : keys)
    {
        const std::string fingerprint = KeyFingerprint::of(k.publicKey);
        const std::string state = KeyRing::name(k.state);

        list.push(Json()
                      .set("fingerprint", fingerprint)
                      .set("state", state)
                      .set("added", k.added)
                      .set("public_key", Crypto::toBase64(k.publicKey)));

        if (!json)
        {
            w.out << fingerprint << "  " << state << "  since " << k.added.substr(0, 10) << "\n";
        }
    }

    Json github = Json::Array{};

    for (const std::string& api : w.ring.githubApis())
    {
        github.push(api);

        if (!json)
        {
            w.out << "GitHub token for " << api << "\n";
        }
    }

    if (json)
    {
        w.out << Json().set("keys", std::move(list)).set("github", std::move(github)).dump(4) << "\n";
    }
    else if (keys.empty())
    {
        w.out << "no approval key is saved on this computer\n";
    }

    return kOk;
}

int KeyCommand::remove(const std::string& id, bool sure, const World& w)
{
    std::string problem;
    std::set<std::string> found;

    for (const SavedKey& k : w.ring.all(&problem))
    {
        if (id.size() >= kShortestId && KeyFingerprint::of(k.publicKey).starts_with(id))
        {
            found.insert(k.publicKey);
        }
    }

    if (!problem.empty())
    {
        w.err << "error: " << problem << "\n";
        return kFail;
    }

    if (found.size() != 1)
    {
        w.err << "error: "
              << (found.empty() ? "no saved key has that fingerprint" : "more than one saved key starts like that")
              << "\n";
        return kFail;
    }

    if (!sure)
    {
        w.err
            << "error: this cannot be undone. If it is the only copy, nobody can open what was sealed to it. Add --yes\n";
        return kUsage;
    }

    if (!w.ring.remove(*found.begin(), &problem))
    {
        w.err << "error: " << problem << "\n";
        return kFail;
    }

    w.out << "removed\n";
    return kOk;
}
