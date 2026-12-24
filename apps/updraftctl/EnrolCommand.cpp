#include "EnrolCommand.h"

#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KeyRing.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;

const char *const kText =
    "usage: updraftctl fleet init (--policy-repo OWNER/REPO | --source URL) --product NAME[=OWNER/REPO] ... [--public-key BASE64]\n"
    "                             [--server URL [--report-token-file FILE]] [--group NAME ...] [-o agent.json]\n"
    "       Writes a config for updraftd. What a machine's owner decides (commands, scripts, telemetry, ...) is in it, switched off.\n";

CommandLine options()
{
    CommandLine p("updraftctl fleet init", "A config for the agent");
    p.add({"policy-repo", "owner/repo", "The GitHub repository with the signed policy", ""})
        .add({"source", "url", "Instead of GitHub: the https address (or file:///) of the update folder", ""})
        .add({"product", "name[=owner/repo]", "A product to keep up to date, and its repository on GitHub (repeatable)", "", {}, true})
        .add({"public-key", "base64", "The publisher's public key (default: that of the saved signing key)", ""})
        .add({"server", "url", "The fleet server to report to", ""})
        .add({"report-token-file", "file", "A file with the server's report token", ""})
        .add({"group", "name", "A host group (repeatable)", "", {}, true})
        .add({"out", "file", "The file to write", "agent.json", {"o"}});
    return p;
}
} // namespace

int EnrolCommand::bad(const std::string &why) { std::cerr << "error: " << why << "\n" << kText; return kUsage; }

int EnrolCommand::run(const std::vector<std::string> &args)
{
    CommandLine p = options();
    std::string why;
    if (!p.parse(args, &why)) return bad(why);
    if (p.helpRequested()) { std::cout << kText << "\n" << p.helpText(); return kOk; }
    return EnrolCommand(p).write();
}

int EnrolCommand::write() const
{
    std::string why;
    Json o;
    if (!where(&o, &why) || !publicKey(&o, &why) || !products(&o, &why) || !report(&o, &why)) return bad(why);
    Json groups = Json::Array{};
    for (const std::string &g : m_p.values("group")) groups.push(g);
    o.set("host_groups", groups);
    switchedOff(&o);
    const std::string text = o.dump(2) + "\n", file = m_p.value("out");
    if (!updraft::agent::AgentConfig::fromJson(text, &why)) return bad(why);
    if (Fs::existsAny(file)) { std::cerr << "error: " << file << " is there already; it is left as it is\n"; return kFail; }
    if (!Fs::writeFileAtomic(file, text, Fs::Access::Private, &why)) { std::cerr << "error: " << why << "\n"; return kFail; }
    std::cout << "wrote " << file << "\n"
              << "On the machine: updraftd install-service --config " << file << " --system\n";
    return kOk;
}

bool EnrolCommand::where(Json *o, std::string *why) const
{
    if (m_p.isSet("policy-repo") == m_p.isSet("source")) { *why = "say where updates come from: --policy-repo or --source"; return false; }
    if (m_p.isSet("policy-repo")) o->set("policy_repo", m_p.value("policy-repo"));
    else o->set("source", Json().set("kind", "https").set("url", m_p.value("source")));
    return true;
}

bool EnrolCommand::publicKey(Json *o, std::string *why) const
{
    std::string key = Text::trimmed(m_p.value("public-key"));
    if (key.empty())
        if (const auto saved = updraft::keys::KeyRing::shared().signer(updraft::keys::Role::Releases)) key = Crypto::toBase64(saved->publicKey);
    if (key.empty()) { *why = "no signing key is saved here: give the publisher's with --public-key"; return false; }
    if (!Crypto::fromBase64(key, 32)) { *why = "--public-key must be an Ed25519 public key, base64 (updraftctl key show)"; return false; }
    o->set("public_key", key);
    return true;
}

bool EnrolCommand::products(Json *o, std::string *why) const
{
    const auto given = m_p.values("product");
    if (given.empty()) { *why = "name at least one --product"; return false; }
    Json list = Json::Array{};
    for (const std::string &g : given) {
        const std::size_t eq = g.find('=');
        Json p = Json().set("name", g.substr(0, eq)).set("channel", "stable");
        if (eq != std::string::npos) p.set("repo", g.substr(eq + 1));
        list.push(p);
    }
    o->set("products", list);
    return true;
}

bool EnrolCommand::report(Json *o, std::string *why) const
{
    if (!m_p.isSet("server")) {
        if (m_p.isSet("report-token-file")) *why = "--report-token-file needs --server";
        return !m_p.isSet("report-token-file");
    }
    std::string url = m_p.value("server");
    while (url.ends_with('/')) url.pop_back();
    if (!url.ends_with("/v1/report")) url += "/v1/report";
    Json r = Json().set("url", url).set("commands", false).set("telemetry", false).set("identify", false).set("posture", false).set("live", false).set("install_logs", false);
    if (m_p.isSet("report-token-file")) {
        const auto token = Fs::readFile(m_p.value("report-token-file"), 4096, why);
        if (!token) return false;
        r.set("token", Text::trimmed(*token));
    }
    o->set("report", r);
    return true;
}

void EnrolCommand::switchedOff(Json *o)
{
    for (const char *what : {"external_installers", "scripts", "downloads", "collect", "os_packages", "os_updates", "vms", "desktop", "terminal", "restart", "netboot"})
        o->set(what, Json().set("enabled", false));
    o->set("wake", Json().set("send", false));
}
