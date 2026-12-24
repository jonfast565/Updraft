#include "EnrolCommand.h"

#include "updraft/agent/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KnownFleet.h"

#include <iostream>

using updraft::base::CommandLine;
using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;

namespace {
constexpr int kOk = 0, kFail = 1, kUsage = 2;

const char *const kText =
    "usage: updraftctl fleet init (--policy-repo OWNER/REPO | --source URL) --product NAME[=OWNER/REPO] ... [--root ROOT.pem]\n"
    "                             [--server URL [--report-token-file FILE]] [--group NAME ...] [-o agent.json]\n"
    "       Writes a config for updraftd. What a machine's owner decides (commands, scripts, telemetry, ...) is in it, switched off.\n";

CommandLine options()
{
    CommandLine p("updraftctl fleet init", "A config for the agent");
    p.add({"policy-repo", "owner/repo", "The GitHub repository with the signed policy", ""})
        .add({"source", "url", "Instead of GitHub: the https address (or file:///) of the update folder", ""})
        .add({"product", "name[=owner/repo]", "A product to keep up to date, and its repository on GitHub (repeatable)", "", {}, true})
        .add({"root", "file", "The fleet's root certificate (default: the one of `updraftctl fleet trust`)", ""})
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
    if (!where(&o, &why) || !rootCertificate(&o, &why) || !products(&o, &why) || !report(&o, &why)) return bad(why);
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

bool EnrolCommand::rootCertificate(Json *o, std::string *why) const
{
    using updraft::certs::Certificate;
    auto root = updraft::keys::KnownFleet::shared().root();
    if (m_p.isSet("root")) {
        const auto pem = Fs::readFile(m_p.value("root"), Certificate::kMaxPem, why);
        root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;
        if (!root) return false;
    }
    if (!root) { *why = "this computer does not know your fleet's root certificate: give it with --root ROOT.pem"; return false; }
    o->set("root_certificate", root->text());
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
