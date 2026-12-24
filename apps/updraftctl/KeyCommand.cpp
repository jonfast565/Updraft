#include "KeyCommand.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/SecretPrompt.h"
#include "updraft/fleet/CommandKeys.h"
#include "updraft/keys/SigningKey.h"

#include <iostream>
#include <set>

using updraft::base::Crypto;
using updraft::base::Json;
using updraft::fleet::KeyFingerprint;
using updraft::keys::KeyRing;
using updraft::keys::Role;
using updraft::keys::SavedKey;
using updraft::keys::SigningKey;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;
constexpr std::size_t kShortestId = 8;
const char *const kUsageText = "usage: updraftctl key import FILE [--for commands|releases]   save a signing key on this computer; the file stays as it is\n"
                               "       updraftctl key show [--json]                          which are saved (never the key itself)\n"
                               "       updraftctl key remove FINGERPRINT --yes               forget one\n"
                               "       updraftctl key github [--api URL] [--forget]          save the GitHub token that publishing uses; it is asked for\n"
                               "       updraftctl key rotation setup|status|run|now|go-on|off  replace the key every 90 days (key rotation --help)\n"
                               "       updraftctl key restore FILE                           take keys back from a backup\n"
                               "A key saved for commands signs releases too, unless another is saved for those.\n";
}

int KeyCommand::run(const std::vector<std::string> &args) { return run(args, {KeyRing::shared(), std::cout, std::cerr, updraft::base::SecretPrompt::read}); }

int KeyCommand::run(const std::vector<std::string> &args, const World &w)
{
    updraft::base::CommandLine p("updraftctl key", "The signing keys saved on this computer");
    p.add({"for", "role", "import: commands or releases", "commands"}).add({"json", "", "show: machine-readable output", ""}).add({"yes", "", "remove: I have another copy, or do not need it", ""}).add({"api", "url", "github: GitHub Enterprise's API address", "https://api.github.com"}).add({"forget", "", "github: remove the saved token", ""}).positionals(1, 2, "import|show|remove|github [FILE|FINGERPRINT]");
    std::string why;
    if (!p.parse(args, &why)) { w.err << "error: " << why << "\n" << kUsageText; return kUsage; }
    if (p.helpRequested()) { w.out << kUsageText; return kOk; }
    const std::string verb = p.positional()[0], what = p.positional().size() > 1 ? p.positional()[1] : std::string();
    const auto role = KeyRing::role(p.value("for"));
    if (verb == "import" && !what.empty() && role) return import(what, *role, w);
    if (verb == "show" && what.empty()) return show(p.isSet("json"), w);
    if (verb == "github" && what.empty()) return github(p.value("api"), p.isSet("forget"), w);
    if (verb == "remove" && !what.empty()) return remove(what, p.isSet("yes"), w);
    w.err << kUsageText;
    return kUsage;
}

int KeyCommand::import(const std::string &file, Role role, const World &w)
{
    if (!w.ring.lasting()) { w.err << "error: this computer has no secret store, so the key would be gone when this command ends\n"; return kFail; }
    const auto key = SigningKey::load(updraft::keys::KeyRef::file(file));
    if (!key.ok()) { w.err << "error: " << key.error << "\n"; return kFail; }
    std::string why;
    if (!w.ring.add(key.key, role, &why)) { w.err << "error: " << why << "\n"; return kFail; }
    w.out << "saved for " << KeyRing::name(role) << " in " << w.ring.where() << ": " << KeyFingerprint::of(SigningKey::publicKeyOf(key.key)) << "\n"
          << "the file is unchanged. Keep a copy of it somewhere safe and offline: without the key nobody can update your machines.\n";
    return kOk;
}

int KeyCommand::github(const std::string &api, bool forget, const World &w)
{
    std::string why;
    if (forget) {
        if (!w.ring.removeGithubToken(api, &why)) { w.err << "error: " << why << "\n"; return kFail; }
        w.out << "removed\n";
        return kOk;
    }
    if (!w.ring.lasting()) { w.err << "error: this computer has no secret store; set GITHUB_TOKEN instead\n"; return kFail; }
    const auto token = w.ask("GitHub token for " + api, &why);
    if (!token || !w.ring.saveGithubToken(api, *token, &why)) { w.err << "error: " << why << "\n"; return kFail; }
    w.out << "saved in " << w.ring.where() << " for " << api << "\n";
    return kOk;
}

int KeyCommand::show(bool json, const World &w)
{
    std::string problem;
    const auto keys = w.ring.all(&problem);
    if (!problem.empty()) { w.err << "error: " << problem << "\n"; return kFail; }
    Json list = Json::Array{};
    for (const SavedKey &k : keys) {
        const std::string fingerprint = KeyFingerprint::of(k.publicKey), state = KeyRing::name(k.state);
        list.push(Json().set("fingerprint", fingerprint).set("role", KeyRing::name(k.role)).set("state", state).set("added", k.added).set("public_key", Crypto::toBase64(k.publicKey)));
        if (!json) w.out << fingerprint << "  " << KeyRing::name(k.role) << "  " << state << "  since " << k.added.substr(0, 10) << "\n";
    }
    Json github = Json::Array{};
    for (const std::string &api : w.ring.githubApis()) {
        github.push(api);
        if (!json) w.out << "GitHub token for " << api << "\n";
    }
    if (json) w.out << Json().set("keys", std::move(list)).set("github", std::move(github)).dump(4) << "\n";
    else if (keys.empty()) w.out << "no signing key is saved on this computer\n";
    return kOk;
}

int KeyCommand::remove(const std::string &id, bool sure, const World &w)
{
    std::string problem;
    std::set<std::string> found;
    for (const SavedKey &k : w.ring.all(&problem))
        if (id.size() >= kShortestId && KeyFingerprint::of(k.publicKey).starts_with(id)) found.insert(k.publicKey);
    if (!problem.empty()) { w.err << "error: " << problem << "\n"; return kFail; }
    if (found.size() != 1) { w.err << "error: " << (found.empty() ? "no saved key has that fingerprint" : "more than one saved key starts like that") << "\n"; return kFail; }
    if (!sure) { w.err << "error: this cannot be undone. If it is the only copy, nobody can update your machines or open what was sealed to it. Add --yes\n"; return kUsage; }
    if (!w.ring.remove(*found.begin(), &problem)) { w.err << "error: " << problem << "\n"; return kFail; }
    w.out << "removed\n";
    return kOk;
}
