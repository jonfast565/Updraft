#include "Fleet.h"
#include "HttpSync.h"
#include "WindowsFiles.h"

#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/base/Url.h"
#include "updraft/fleet/CommandBuilder.h"
#include "updraft/fleet/CommandSigner.h"
#include "updraft/fleet/RuleLanguage.h"
#include "updraft/fleet/RuleSchema.h"
#include "updraft/publish/SigningKey.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <map>
#include <thread>

using updraft::base::CommandLine;
using updraft::base::Json;
using updraft::base::Text;

namespace {

constexpr int kOk = 0, kFail = 1, kUsage = 2;

// The admin API of one server, with one token.
class Admin {
public:
    Admin(std::string server, std::string token) : m_server(std::move(server)), m_token(std::move(token)) {}

    // One call; nullopt (and *error) when it can't be made or the server says no.
    std::optional<Json> call(const std::string &method, const std::string &path, const std::string &body, std::string *error,
                             const std::map<std::string, std::string> &query = {}) const
    {
        const auto u = updraft::base::Url::parse(m_server);
        if (!u || (u->scheme() != "https" && u->scheme() != "http")) { *error = "--server must be an http(s) URL"; return std::nullopt; }
        std::string base = m_server.substr(0, m_server.find_first_of("?#"));
        while (!base.empty() && base.back() == '/') base.pop_back();
        std::string q;
        for (const auto &[k, v] : query) q += (q.empty() ? "?" : "&") + updraft::base::Url::percentEncode(k) + "=" + updraft::base::Url::percentEncode(v);
        updraft::io::HttpRequest req;
        req.method = method;
        req.url = base + path + q;
        req.body = body;
        req.setHeader("Authorization", "Bearer " + m_token);   // redirects are not followed: the token stays here
        if (!body.empty()) req.setHeader("Content-Type", "application/json");
        req.timeoutMs = 30000;
        const HttpSync::Reply r = HttpSync::run(std::move(req));
        const Json o = Json::parse(r.body).value_or(Json());
        if (r.status == 401) { *error = "the fleet server refused the token (--token)"; return std::nullopt; }
        if (r.status != 200 || !r.error.empty()) {
            *error = r.status && r.error.empty() ? Text::trimmed("fleet server: HTTP " + std::to_string(r.status) + " " + o["message"].asString()) : r.error;
            return std::nullopt;
        }
        return o;
    }

private:
    std::string m_server, m_token;
};

std::string num(const Json &v) { return std::to_string(v.asInt()); }
std::string padded(std::string s, std::size_t width) { return s.size() < width ? s + std::string(width - s.size(), ' ') : s; }
std::string left(const std::string &s, std::size_t n) { return s.substr(0, n); }
int fail(const std::string &why) { std::cerr << "error: " << why << "\n"; return kFail; }
void printJson(const Json &j) { std::cout << j.dump(4) << "\n"; }

// The verbs, one handler each.
class Verbs {
public:
    explicit Verbs(const CommandLine &p) : m_p(p), m_admin(p.value("server"), FleetCommand::tokenOr(p.value("token"))) {}

    int machines() const
    {
        std::string why;
        const auto r = m_admin.call("GET", "/admin/machines", {}, &why);
        if (!r) return fail(why);
        if (m_p.isSet("json")) { printJson(*r); return kOk; }
        const auto &ms = (*r)["machines"].array();
        if (ms.empty()) { std::cout << "no machines yet\n"; return kOk; }
        for (const Json &m : ms) {
            const Json &c = m["compliance"];
            std::vector<std::string> products;
            for (const Json &pv : m["products"].array()) products.push_back(pv["product"].asString() + ' ' + pv["installed"].asString());
            const std::string &label = m["label"].asString();
            std::cout << left(m["id"].asString(), 12) << "  " << padded(m["presence"].asString(), 8) << "  " << (label.empty() ? "-" : label)
                      << "  [" << Text::join(products, ", ") << "]  pass " << num(c["pass"]) << " fail " << num(c["fail"]) << " unknown "
                      << num(c["unknown"]) << "\n";
        }
        return kOk;
    }

    int compliance() const
    {
        std::string why;
        const auto r = m_admin.call("GET", "/admin/compliance", {}, &why);
        if (!r) return fail(why);
        if (m_p.isSet("json")) { printJson(*r); return kOk; }
        const auto &rules = (*r)["rules"].array();
        if (rules.empty()) { std::cout << "no compliance rules (PUT /admin/rules, or add one in the console)\n"; return kOk; }
        bool anyFail = false;
        for (const Json &o : rules) {
            std::cout << o["id"].asString() << ": pass " << num(o["pass"]) << ", fail " << num(o["fail"]) << ", unknown " << num(o["unknown"])
                      << "   " << o["title"].asString() << "\n";
            for (const Json &f : o["failing"].array()) {
                std::cout << "    " << left(f["machine"].asString(), 12) << "  " << f["evidence"].asString() << "\n";
                anyFail = true;
            }
        }
        return m_p.isSet("fail-on-noncompliant") && anyFail ? kFail : kOk;   // for scripts and CI
    }

    int push() const
    {
        using namespace updraft::fleet;
        const auto action = CommandCodec::actionFromName(m_p.value("action"));
        if (!action) { std::cerr << "error: --action must be install, rollback, check-now, pause, resume, run-script, fetch, netboot, packages or vm\n"; return kUsage; }
        Script script;
        if (*action == CommandAction::RunScript && !readScript(&script)) return kUsage;
        Fetch fetch;
        if (*action == CommandAction::Fetch && !readFetch(&fetch)) return kUsage;
        Netboot netboot;
        if (*action == CommandAction::Netboot && !readProfiles(&netboot)) return kUsage;
        Packages packages;
        if (*action == CommandAction::Packages && !readPackages(&packages)) return kUsage;
        Vms vms;
        if (*action == CommandAction::Vm && !readVms(&vms)) return kUsage;
        CommandTarget target;
        target.all = m_p.isSet("all");
        target.groups = m_p.values("group");
        target.machines = m_p.values("machine");
        if (int(target.all) + int(!target.groups.empty()) + int(!target.machines.empty()) != 1) {
            std::cerr << "error: choose exactly one of --all, --group G (repeatable), --machine ID (repeatable)\n";
            return kUsage;
        }
        const auto key = updraft::publish::SigningKey::load(m_p.value("key"));
        if (!key.ok()) { std::cerr << "error: " << key.error << "\n"; return kUsage; }
        std::string why;
        const auto existing = m_admin.call("GET", "/admin/commands", {}, &why);
        if (!existing) return fail(why);
        const int minutes = m_p.isSet("valid-for") ? std::atoi(m_p.value("valid-for").c_str()) : 24 * 60;
        const auto now = updraft::base::Time::now();
        const std::int64_t last = CommandBuilder::highestSerial((*existing)["commands"]);
        const auto built = *action == CommandAction::RunScript ? CommandBuilder::buildScript(script, target, now, last, minutes)
            : *action == CommandAction::Fetch                  ? CommandBuilder::buildFetch(fetch, target, now, last, minutes)
            : *action == CommandAction::Netboot                ? CommandBuilder::buildNetboot(netboot, target, now, last, minutes)
            : *action == CommandAction::Packages               ? CommandBuilder::buildPackages(packages, target, now, last, minutes)
            : *action == CommandAction::Vm                     ? CommandBuilder::buildVms(vms, target, now, last, minutes)
            : CommandBuilder::build(*action, m_p.value("product"), m_p.value("version"), target, m_p.isSet("override-window"), now, last, minutes,
                                    m_p.value("accept-license"));
        if (!built.command) { std::cerr << "error: " << built.error << "\n"; return kUsage; }
        const std::string envelope = CommandSigner::sign(*built.command, key.key);
        if (envelope.empty()) return fail("could not sign the command with that key");
        if (m_p.isSet("dry-run")) { std::cout << envelope << "\n"; return kOk; }
        const auto sent = m_admin.call("POST", "/admin/commands", envelope, &why);
        if (!sent) return fail(why);
        std::cout << "queued " << (*sent)["id"].asString() << " (serial " << built.command->serial << "); machines pick it up at their next report\n";
        if (*action != CommandAction::CheckNow && *action != CommandAction::Pause && *action != CommandAction::Resume) std::cout << "follow it: updraftctl fleet output --command " << (*sent)["id"].asString() << " --machine ID --follow\n";
        return kOk;
    }

    // fleet output: the script's output so far (stdout here, stderr on stderr), then its result. --follow waits for the end.
    // fleet installs --machine ID: the machine's recent installs and their log ids, newest first.
    int installs() const
    {
        const auto machines = m_p.values("machine");
        if (machines.size() != 1) { std::cerr << "error: installs needs one --machine ID\n"; return kUsage; }
        std::string why;
        const auto list = m_admin.call("GET", "/admin/machines/" + machines[0] + "/installs", {}, &why);
        if (!list) return fail(why);
        if (m_p.isSet("json")) { printJson(*list); return kOk; }
        if ((*list)["installs"].array().empty()) std::cout << "no install logs from this machine (it needs report.install_logs)\n";
        for (const Json &i : (*list)["installs"].array())
            std::cout << i["started"].asString() << "  " << i["product"].asString() << " " << i["version"].asString() << "  " << i["kind"].asString()
                      << "  " << i["state"].asString() << "  " << i["log"].asString() << "\n";
        return kOk;
    }

    // fleet output --log: an install's log instead (report.install_logs; the log ids come from fleet installs).
    int output() const
    {
        const std::string id = m_p.value("command"), log = m_p.value("log");
        const auto machines = m_p.values("machine");
        if (id.empty() == log.empty() || machines.size() != 1) {
            std::cerr << "error: output needs --command ID or --log ID, and one --machine ID\n";
            return kUsage;
        }
        const std::string path = log.empty() ? "/admin/commands/" + id + "/output" : "/admin/machines/" + machines[0] + "/installs/" + log + "/output";
        std::int64_t after = 0;
        for (;;) {
            std::string why;
            const auto page = log.empty() ? m_admin.call("GET", path, {}, &why, {{"machine", machines[0]}, {"after", std::to_string(after)}})
                                          : m_admin.call("GET", path, {}, &why, {{"after", std::to_string(after)}});
            if (!page) return fail(why);
            for (const Json &c : (*page)["chunks"].array()) (c["stream"].asString() == "err" ? std::cerr : std::cout) << c["data"].asString() << std::flush;
            after = (*page)["next"].asInt(after);
            if ((*page)["more"].asBool()) continue;
            if ((*page)["final"].asBool()) return log.empty() ? result(id, machines[0], (*page)["truncated"].asBool()) : installResult(machines[0], log);
            if (!m_p.isSet("follow")) { std::cerr << "(still running)\n"; return kOk; }
            std::this_thread::sleep_for(std::chrono::seconds(3));
        }
    }

    int status() const
    {
        const int stale = m_p.isSet("stale-days") ? std::atoi(m_p.value("stale-days").c_str()) : 7;
        const double maxRate = m_p.isSet("max-failure-rate") ? std::atof(m_p.value("max-failure-rate").c_str()) : 0.05;
        std::string why;
        const auto s = FleetCommand::summary(m_p.value("server"), FleetCommand::tokenOr(m_p.value("token")), m_p.value("product"),
                                             m_p.value("channel"), stale, &why);
        if (!s) return fail(why);
        if (m_p.isSet("json")) { printJson(*s); return kOk; }
        const auto &products = (*s)["products"].array();
        if (products.empty()) { std::cout << "no reports yet\n"; return kOk; }
        for (const Json &pr : products) printProduct(pr, stale, maxRate);
        return kOk;
    }

private:
    // --script FILE --interpreter NAME [--arg A]... [--timeout-min N] [--check NAME:KIND:VALUE]...
    // --url and the file's identity: --sha256 and --size, or --from-file to take both from a local copy of the same file.
    bool readFetch(updraft::fleet::Fetch *f) const
    {
        f->url = m_p.value("url");
        const auto u = updraft::base::Url::parse(f->url);
        const std::string path = u ? u->path() : std::string();
        f->name = m_p.isSet("name") ? m_p.value("name") : updraft::base::Url::percentDecode(path.substr(path.find_last_of('/') + 1));
        if (m_p.isSet("from-file")) return hashLocal(m_p.value("from-file"), f);
        f->sha256 = updraft::base::Text::lower(m_p.value("sha256"));
        f->size = std::atoll(m_p.value("size").c_str());
        if (f->sha256.empty() || f->size <= 0) { std::cerr << "error: fetch needs --sha256 HEX and --size BYTES, or --from-file LOCAL_COPY\n"; return false; }
        return true;
    }

    // --profiles FILE: the boot server's whole set of profiles ({"profiles": []} clears it).
    bool readProfiles(updraft::fleet::Netboot *n) const
    {
        std::string why;
        if (!m_p.isSet("profiles")) { std::cerr << "error: netboot needs --profiles FILE (updraftctl fleet netboot example --kind debian --dir D)\n"; return false; }
        if (updraft::fleet::ProfilesFile::read(m_p.value("profiles"), n, &why)) return true;
        std::cerr << "error: --profiles: " << why << "\n";
        return false;
    }

    // --install NAME[=VERSION] ... | --remove NAME ... | --refresh
    bool readPackages(updraft::fleet::Packages *p) const
    {
        using updraft::fleet::Packages;
        const auto install = m_p.values("install"), remove = m_p.values("remove");
        if (int(!install.empty()) + int(!remove.empty()) + int(m_p.isSet("refresh")) != 1) {
            std::cerr << "error: packages needs one of --install NAME[=VERSION] (repeatable), --remove NAME (repeatable) or --refresh\n";
            return false;
        }
        p->op = !install.empty() ? Packages::Op::Install : !remove.empty() ? Packages::Op::Remove : Packages::Op::Refresh;
        for (const std::string &a : install.empty() ? remove : install) {
            const std::size_t eq = a.find('=');
            p->packages.push_back({a.substr(0, eq), eq == std::string::npos ? std::string() : a.substr(eq + 1)});
        }
        std::string why;
        if (Packages::read(Packages::toJson(*p), p, &why)) return true;
        std::cerr << "error: " << why << "\n";
        return false;
    }

    // --vms FILE: {"vms": [...]} or the list itself (updraftctl fleet vm example writes one).
    bool readVms(updraft::fleet::Vms *v) const
    {
        std::string why;
        if (!m_p.isSet("vms")) { std::cerr << "error: vm needs --vms FILE (updraftctl fleet vm example --dir D)\n"; return false; }
        const auto text = updraft::base::Fs::readFile(m_p.value("vms"), 1 << 20, &why);
        const auto json = text ? Json::parse(*text, &why) : std::nullopt;
        if (json && updraft::fleet::Vms::read(json->isObject() ? (*json)["vms"] : *json, v, &why)) return true;
        std::cerr << "error: --vms: " << why << "\n";
        return false;
    }

    static bool hashLocal(const std::string &path, updraft::fleet::Fetch *f)
    {
        std::int64_t size = 0;
        const auto digest = updraft::base::Sha256::file(path, &size);
        if (!digest) { std::cerr << "error: --from-file: cannot read " << path << "\n"; return false; }
        f->sha256 = updraft::base::Crypto::toHex(*digest);
        f->size = size;
        return true;
    }

    bool readScript(updraft::fleet::Script *s) const
    {
        using namespace updraft::fleet;
        std::string why;
        const auto body = updraft::base::Fs::readFile(m_p.value("script"), Script::kMaxBody + 1, &why);
        if (!body) { std::cerr << "error: --script: cannot read " << m_p.value("script") << ": " << why << "\n"; return false; }
        s->body = *body;
        s->interpreter = m_p.isSet("interpreter") ? m_p.value("interpreter") : "sh";
        s->args = m_p.values("arg");
        if (m_p.isSet("timeout-min")) s->timeoutSec = std::atoi(m_p.value("timeout-min").c_str()) * 60;
        for (const std::string &spec : m_p.values("check")) {
            const auto a = spec.find(':'), b = a == std::string::npos ? a : spec.find(':', a + 1);
            const auto kind = b == std::string::npos ? std::nullopt : Script::kindFromName(spec.substr(a + 1, b - a - 1));
            if (!kind) { std::cerr << "error: --check must be NAME:KIND:VALUE (KIND exit-code, output-contains, file-exists or program)\n"; return false; }
            s->checks.push_back({spec.substr(0, a), *kind, spec.substr(b + 1), {}});
        }
        return true;
    }

    int installResult(const std::string &machine, const std::string &log) const
    {
        std::string why;
        const auto list = m_admin.call("GET", "/admin/machines/" + machine + "/installs", {}, &why);
        if (!list) return fail(why);
        for (const Json &i : (*list)["installs"].array()) {
            if (i["log"].asString() != log) continue;
            std::cerr << "\n-- " << i["kind"].asString() << " " << i["product"].asString() << " " << i["version"].asString() << ": " << i["state"].asString()
                      << (i["truncated"].asBool() ? ", log truncated" : "") << "\n";
            return i["state"].asString() == "succeeded" ? kOk : kFail;
        }
        return fail("no such install log");
    }

    int result(const std::string &id, const std::string &machine, bool truncated) const
    {
        std::string why;
        const auto all = m_admin.call("GET", "/admin/commands/" + id + "/machines", {}, &why);
        if (!all) return fail(why);
        for (const Json &m : (*all)["machines"].array()) {
            if (m["machine"].asString() != machine) continue;
            if (!m["install"].asString().empty()) return installResult(machine, id);   // judged by how the install went
            std::cerr << "\n-- " << m["outcome"].asString() << (m["code"].asString().empty() ? "" : " (" + m["code"].asString() + ")");
            if (m["exit_code"].isNull()) { std::cerr << "\n"; return m["outcome"].asString() == "applied" ? kOk : kFail; }
            std::cerr << ", exit code " << num(m["exit_code"]) << (m["timed_out"].asBool() ? ", timed out" : "") << ", " << num(m["bytes"]) << " byte(s)"
                      << (truncated ? ", output truncated" : "") << "\n";
            for (const Json &c : m["checks"].array()) std::cerr << "   " << (c["pass"].asBool() ? "pass " : "FAIL ") << c["name"].asString() << "\n";
            return m["outcome"].asString() == "applied" ? kOk : kFail;
        }
        return fail("no result from that machine yet");
    }

    // "<a> ×<n>" for each entry of a list, joined.
    static std::string counted(const Json &list, const std::string &name, const std::string &count, const std::string &sep)
    {
        std::vector<std::string> parts;
        for (const Json &v : list.array()) parts.push_back(v[name].asString() + " ×" + num(v[count]));
        return Text::join(parts, sep);
    }

    static void printProduct(const Json &pr, int stale, double maxRate)
    {
        std::cout << pr["product"].asString() << ": " << num(pr["machines"]) << " machine(s)\n";
        std::cout << "  versions:   " << counted(pr["versions"], "version", "machines", "   ") << "\n";
        bool above = false;
        if (const std::string n = FleetCommand::newestVersionLine(pr, maxRate, &above); !n.empty()) {
            char pct[32];
            std::snprintf(pct, sizeof pct, "%g", maxRate * 100);
            std::cout << "  " << n << (above ? std::string("   <- above ") + pct + "%: consider pausing the rollout" : std::string()) << "\n";
        }
        std::vector<std::string> failures, ready;
        for (const Json &f : pr["failures"].array())
            failures.push_back(f["version"].asString() + " " + f["error_code"].asString() + " ×" + num(f["count"]));
        std::cout << "  failures:   " << (failures.empty() ? "none" : Text::join(failures, ", ")) << "\n";
        std::cout << "  rollbacks:  " << num(pr["rollbacks"]) << "\n";
        for (const Json &r : pr["ready"].array())
            ready.push_back(r["version"].asString() + " ×" + num(r["machines"]) + " (" + r["reason"].asString() + ")");
        if (!ready.empty()) std::cout << "  downloaded: " << Text::join(ready, "   ") << "\n";
        if (const std::string sch = counted(pr["scheduled"], "install_at", "machines", "   "); !sch.empty())
            std::cout << "  installs at: " << sch << "\n";
        const auto &staleList = pr["stale"].array();
        std::cout << "  not seen for " << stale << " day(s): " << (staleList.empty() ? "none" : std::to_string(staleList.size())) << "\n";
        for (const Json &m : staleList)
            std::cout << "    " << m["machine"].asString() << "  " << m["version"].asString() << "  last seen " << m["last_seen"].asString() << "\n";
    }

    const CommandLine &m_p;
    Admin m_admin;
};

// updraftctl fleet rules check FILE [--json]   |   updraftctl fleet rules reference
int rules(const std::vector<std::string> &args)
{
    using namespace updraft::fleet;
    CommandLine p("updraftctl fleet rules", "The compliance rule language");
    p.add({"json", "", "check: print the compiled rules as the JSON the server stores", ""}).positionals(1, 2, "check FILE | reference");
    std::string why;
    const bool parsed = p.parse(args, &why) && !p.helpRequested();
    const auto &a = p.positional();
    if (parsed && a.size() == 1 && a[0] == "reference") { std::cout << RuleSchema::markdown(); return kOk; }
    if (!parsed || a.size() != 2 || a[0] != "check") {
        std::cerr << "usage: updraftctl fleet rules check FILE [--json]\n       updraftctl fleet rules reference\n";
        return kUsage;
    }
    const auto text = updraft::base::Fs::readFile(a[1], 16 * 1024 * 1024, &why);
    if (!text) return fail("cannot read " + a[1] + ": " + why);
    const RuleLanguage::Result r = RuleLanguage::parse(*text);
    for (const Diagnostic &d : r.errors) std::cerr << a[1] << ":" << d.line << ":" << d.column << ": error: " << d.message << "\n";
    if (!r.ok()) { std::cerr << r.errors.size() << " error(s); nothing was accepted\n"; return kFail; }
    if (!p.isSet("json")) { std::cout << r.rules.size() << " rule(s) OK\n"; return kOk; }
    Json list = Json::Array();
    for (const ComplianceRule &rule : r.rules) list.push(RuleParser::toJson(rule));
    printJson(Json().set("rules", std::move(list)));
    return kOk;
}

// Files into DIR, none of them over one that is already there.
int writeNew(const std::string &dir, const std::vector<std::pair<std::string, std::string>> &files)
{
    std::string why;
    if (!updraft::base::Fs::makeDirs(dir, &why)) return fail("cannot create " + dir + ": " + why);
    for (const auto &[name, text] : files)
        if (updraft::base::Fs::existsAny(dir + "/" + name)) return fail(dir + "/" + name + " already exists; nothing was written");
    for (const auto &[name, text] : files)
        if (!updraft::base::Fs::writeFileAtomic(dir + "/" + name, text, &why)) return fail(why);
    return kOk;
}

// updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows --dir DIR [--arch arm64] [--hypervisor vmware|qemu]:
// a profiles file and its answer file to start from. netboot windows-files: WinPE's files out of an install ISO.
int netboot(const std::vector<std::string> &args)
{
    using updraft::fleet::ProfilesFile;
    if (!args.empty() && args[0] == "windows-files") return WindowsFiles::run(std::vector<std::string>(args.begin() + 1, args.end()));
    CommandLine p("updraftctl fleet netboot", "Boot profiles for the boot server role");
    p.add({"kind", "kind", "debian, ubuntu, rhel or windows", ""}).add({"dir", "folder", "where to write profiles.json and the answer file", ""})
        .add({"arch", "arch", "amd64 (default) or arm64", ""}).add({"hypervisor", "name", "vmware or qemu: the guest tools to install (default none)", ""})
        .positionals(1, 1, "example");
    std::string why;
    const bool parsed = p.parse(args, &why) && !p.helpRequested();
    const ProfilesFile::Example e = ProfilesFile::example(p.value("kind"), p.isSet("arch") ? p.value("arch") : "amd64",
                                                          p.isSet("hypervisor") ? p.value("hypervisor") : "none");
    if (!parsed || p.positional()[0] != "example" || e.profiles.empty() || !p.isSet("dir")) {
        std::cerr << "usage: updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
                     "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]\n";
        return kUsage;
    }
    const std::string dir = p.value("dir");
    if (const int rc = writeNew(dir, {{"profiles.json", e.profiles}, {e.configName, e.config}}); rc != kOk) return rc;
    std::cout << "wrote " << dir << "/profiles.json and " << dir << "/" << e.configName << "\n";
    if (p.value("kind") == "windows") {
        std::cout << "next: set the MAC, host name and the lab password (REPLACE-ME); copy WinPE's files out of the ISO\n"
                  << "      (updraftctl fleet netboot windows-files ISO --dir D), fetch them, the drivers and the tools .zip to the\n"
                  << "      boot server, put their SHA-256s in; the boot server needs netboot.windows (wimboot, the share); then\n"
                  << "      updraftctl fleet push ... --action netboot --profiles " << dir << "/profiles.json --machine BOOT_SERVER_ID\n";
        return kOk;
    }
    std::cout << "next: set the MAC and host name, fetch the kernel and initrd" << (p.value("kind") == "ubuntu" ? " and the ISO" : "")
              << " to the boot server (push --action fetch), put their SHA-256s in, then\n"
              << "      updraftctl fleet push ... --action netboot --profiles " << dir << "/profiles.json --machine BOOT_SERVER_ID\n";
    return kOk;
}

// updraftctl fleet vm example --dir DIR --hypervisor fusion|utm: a VM list and the netboot profiles that install it
// (Debian arm64, the hypervisor's guest tools), with the same MAC in both.
int vm(const std::vector<std::string> &args)
{
    using updraft::fleet::ProfilesFile;
    CommandLine p("updraftctl fleet vm", "Virtual machines for the VM host role");
    p.add({"dir", "folder", "where to write vms.json, profiles.json and the answer file", ""})
        .add({"hypervisor", "name", "fusion or utm", ""}).add({"guest", "name", "debian (default) or windows", ""}).positionals(1, 1, "example");
    std::string why;
    const std::string hv = p.parse(args, &why) && !p.helpRequested() ? p.value("hypervisor") : std::string();
    const std::string guest = p.isSet("guest") ? p.value("guest") : "debian";
    if ((hv != "fusion" && hv != "utm") || (guest != "debian" && guest != "windows") || p.positional().empty() || p.positional()[0] != "example" ||
        !p.isSet("dir")) {
        std::cerr << "usage: updraftctl fleet vm example --hypervisor fusion|utm --dir DIR [--guest debian|windows]\n";
        return kUsage;
    }
    const bool windows = guest == "windows";
    const ProfilesFile::Example e = ProfilesFile::example(guest, "arm64", hv == "fusion" ? "vmware" : "qemu");
    const std::string mac = hv == "fusion" ? "00:50:56:00:12:34" : "52:54:00:12:34:56";
    Json vm;
    vm.set("op", "create").set("name", "lab01").set("hypervisor", hv).set("mac", mac).set("network", "lab").set("boot", "ipxe-disk").set("start", true)
        .set("spec", Json().set("arch", "arm64").set("cpus", windows ? 4 : 2).set("memory_mib", windows ? 4096 : 2048)
                          .set("disk_gib", windows ? 64 : 20).set("guest", guest));
    Json list = Json::Array{};
    list.push(std::move(vm));
    const std::string dir = p.value("dir");
    if (const int rc = writeNew(dir, {{"vms.json", Json().set("vms", std::move(list)).dump(2) + "\n"}, {"profiles.json", e.profiles}, {e.configName, e.config}}); rc != kOk)
        return rc;
    std::cout << "wrote " << dir << "/vms.json, profiles.json and " << e.configName << " (lab01, " << mac << ", on the owner's network \"lab\")\n"
              << (windows ? "next: copy WinPE's files out of the ISO (updraftctl fleet netboot windows-files), fetch them, the drivers, the\n"
                            "      tools .zip and ipxe-arm64.efi to the VM host, set the lab password, put their SHA-256s in, then\n"
                          : "next: fetch the arm64 kernel and initrd and ipxe-arm64.efi to the VM host, put their SHA-256s in, then\n")
              << "      updraftctl fleet push ... --action netboot --profiles " << dir << "/profiles.json --machine VM_HOST_ID\n"
              << "      updraftctl fleet push ... --action vm --vms " << dir << "/vms.json --machine VM_HOST_ID\n";
    return kOk;
}

const char *const kUsageText =
    "usage: updraftctl fleet status --server URL --token T [--product P] [--channel C] [--stale-days N] [--max-failure-rate R] [--json]\n"
    "       updraftctl fleet machines|compliance --server URL --token T [--json] [--fail-on-noncompliant]\n"
    "       updraftctl fleet rules check FILE [--json] | reference      (the rule language; no server needed)\n"
    "       updraftctl fleet push --server URL --token T --key FILE --action install|rollback|check-now|pause|resume [--product P --version V]\n"
    "                             (--all | --group G ... | --machine ID ...) [--valid-for MIN] [--override-window] [--accept-license NAME] [--dry-run]\n"
    "       updraftctl fleet push ... --action run-script --script FILE [--interpreter sh] [--arg A ...] [--timeout-min N] [--check NAME:KIND:VALUE ...]\n"
    "       updraftctl fleet push ... --action fetch --url URL [--name FILE] (--sha256 HEX --size BYTES | --from-file LOCAL_COPY)\n"
    "       updraftctl fleet push ... --action netboot --profiles FILE      (the boot server's profiles; {\"profiles\": []} clears them)\n"
    "       updraftctl fleet push ... --action packages (--install NAME[=VERSION] ... | --remove NAME ... | --refresh)\n"
    "       updraftctl fleet push ... --action vm --vms FILE                 (create, start, stop or delete VMs on a VM host)\n"
    "       updraftctl fleet netboot example --kind debian|ubuntu|rhel|windows --dir DIR [--arch amd64|arm64] [--hypervisor vmware|qemu]\n"
    "       updraftctl fleet netboot windows-files ISO-OR-FOLDER --dir DIR [--name PREFIX]   (WinPE's files for a windows profile)\n"
    "       updraftctl fleet vm example --hypervisor fusion|utm --dir DIR [--guest debian|windows]\n"
    "       updraftctl fleet output --server URL --token T (--command ID | --log ID) --machine ID [--follow]\n"
    "       updraftctl fleet installs --server URL --token T --machine ID [--json]\n";

CommandLine options()
{
    CommandLine p("updraftctl fleet", "The fleet server's admin API");
    p.add({"server", "url", "Fleet server base URL (updraft-fleet-server)", ""})
        .add({"token", "token", "Admin token (or UPDRAFT_FLEET_TOKEN)", ""})
        .add({"product", "name", "Only this product (push: the product to install or roll back)", ""})
        .add({"channel", "name", "Only machines on this channel", ""})
        .add({"stale-days", "n", "List machines not seen for this many days (default 7)", ""})
        .add({"max-failure-rate", "rate", "Warn when the newest version fails more often than this (default 0.05)", ""})
        .add({"json", "", "Print the server's JSON", ""})
        .add({"fail-on-noncompliant", "", "compliance: exit 1 when any machine fails a rule", ""})
        .add({"action", "name", "push: install, rollback, check-now, pause, resume, run-script, fetch, netboot, packages or vm", ""})
        .add({"version", "x.y.z", "push install: version to install", ""})
        .add({"all", "", "push: every machine", ""})
        .add({"group", "group", "push: machines in this host group (repeatable)", "", {}, true})
        .add({"machine", "id", "push: this machine id (repeatable)", "", {}, true})
        .add({"key", "file", "push: Ed25519 secret key file (or UPDRAFT_SIGNING_KEY)", ""})
        .add({"valid-for", "minutes", "push: minutes the command stays valid (default 1440)", ""})
        .add({"override-window", "", "push install: ignore the maintenance window", ""})
        .add({"accept-license", "name", "push install: the licence of a vendor installer you accept for these machines", ""})
        .add({"dry-run", "", "push: print the signed command instead of sending it", ""})
        .add({"script", "file", "push run-script: the script to run (at most 48 KiB)", ""})
        .add({"interpreter", "name", "push run-script: sh, bash, zsh, powershell, pwsh, cmd or python3 (default sh)", ""})
        .add({"arg", "value", "push run-script: an argument for the script (repeatable)", "", {}, true})
        .add({"timeout-min", "minutes", "push run-script: stop the script after this long (default 30, at most 240)", ""})
        .add({"check", "name:kind:value", "push run-script: exit-code, output-contains, file-exists or program (repeatable)", "", {}, true})
        .add({"url", "url", "push fetch: where the file is (https, or http to the machine itself)", ""})
        .add({"name", "file", "push fetch: the file name in the machine's downloads folder (default: from the URL)", ""})
        .add({"sha256", "hex", "push fetch: the file's SHA-256", ""})
        .add({"size", "bytes", "push fetch: the file's size", ""})
        .add({"from-file", "path", "push fetch: a local copy of the file, for its SHA-256 and size", ""})
        .add({"profiles", "file", "push netboot: the boot profiles (JSON; \"config\": \"@file\" reads an answer file next to it)", ""})
        .add({"install", "name[=version]", "push packages: install this OS package (repeatable)", "", {}, true})
        .add({"remove", "name", "push packages: remove this OS package (repeatable; the owner must allow removal)", "", {}, true})
        .add({"refresh", "", "push packages: refresh the package lists", ""})
        .add({"vms", "file", "push vm: the virtual machines (JSON, as fleet vm example writes)", ""})
        .add({"command", "id", "output: the command id push printed", ""})
        .add({"follow", "", "output: keep printing until the script or install ends", ""})
        .add({"log", "id", "output: an install log id from fleet installs", ""})
        .positionals(1, 1, "status|machines|compliance|push|output|installs");
    return p;
}

} // namespace

std::string FleetCommand::tokenOr(const std::string &given)
{
    if (!given.empty()) return given;
    const char *env = std::getenv("UPDRAFT_FLEET_TOKEN");
    return env ? env : "";
}

std::optional<Json> FleetCommand::summary(const std::string &server, const std::string &token, const std::string &product,
                                          const std::string &channel, int staleDays, std::string *error)
{
    std::map<std::string, std::string> q{{"stale_days", std::to_string(staleDays)}};
    if (!product.empty()) q["product"] = product;
    if (!channel.empty()) q["channel"] = channel;
    return Admin(server, token).call("GET", "/admin/fleet", {}, error, q);
}

std::string FleetCommand::newestVersionLine(const Json &product, double maxRate, bool *above)
{
    const Json &n = product["newest"];
    *above = false;
    if (n.object().empty()) return {};
    const double rate = n["failure_rate"].asNumber();
    *above = rate > maxRate;
    char pct[32];
    std::snprintf(pct, sizeof pct, rate * 100 < 10 ? "%.1f" : "%.0f", rate * 100);
    return "newest " + n["version"].asString() + ": " + num(n["attempts"]) + " attempt(s), " + num(n["failed"]) + " failed (" + pct + "%)";
}

int FleetCommand::run(const std::vector<std::string> &args)
{
    if (!args.empty() && args[0] == "rules") return rules(std::vector<std::string>(args.begin() + 1, args.end()));
    if (!args.empty() && args[0] == "netboot") return netboot(std::vector<std::string>(args.begin() + 1, args.end()));
    if (!args.empty() && args[0] == "vm") return vm(std::vector<std::string>(args.begin() + 1, args.end()));
    CommandLine p = options();
    std::string why;
    if (!p.parse(args, &why)) { std::cerr << "error: " << why << "\n" << kUsageText; return kUsage; }
    if (p.helpRequested()) { std::cout << kUsageText << "\n" << p.helpText(); return kOk; }
    using Handler = int (Verbs::*)() const;
    static const std::map<std::string, Handler> kVerbs{
        {"status", &Verbs::status}, {"machines", &Verbs::machines}, {"compliance", &Verbs::compliance}, {"push", &Verbs::push},
        {"output", &Verbs::output}, {"installs", &Verbs::installs}};
    const auto verb = kVerbs.find(p.positional()[0]);
    if (verb == kVerbs.end() || !p.isSet("server")) { std::cerr << kUsageText; return kUsage; }
    const Verbs verbs(p);
    return (verbs.*verb->second)();
}
