// The agent config parser against a corpus: every field it produces (or the error) for each input, compared with the
// results the Qt parser gave before the std port (data/agent_config.golden). Set UPDRAFT_WRITE_GOLDEN=<path> to
// write the current results instead of comparing.
#include "updraft/agent/AgentConfig.h"
#include "updraft/base/AppPaths.h"
#include "updraft/base/Platform.h"

#include "Test.h"

#include <fstream>
#include <sstream>
#include "Files.h"
#include "Urls.h"
#include "Utility.h"
#include <string>

using namespace updraft;
using namespace updraft::agent;

namespace {
// One spelling for the field types: strings as they are, URLs encoded (empty when unset).
std::string S(const std::string &s) { return s; }
std::string S(const char *s) { return s; }
std::string S(const ::updraft::test::Url &u) { return u.isEmpty() ? std::string() : u.toEncoded(); }
template <class List> std::string L(const List &l)
{
    std::string out = "[";
    for (const auto &x : l) out += (out.size() > 1 ? "|" : "") + S(x);
    return out + "]";
}
std::string B(bool b) { return b ? "true" : "false"; }
std::string W(const MaintenanceWindow &w)
{
    std::string d;
    for (int x : w.days) d += std::to_string(x);
    return w.enabled ? std::to_string(w.startMinute) + "-" + std::to_string(w.endMinute) + "/" + d : "off";
}
std::string Sch(const InstallSchedule &s)
{
    return (s.notBefore ? std::to_string(std::chrono::duration_cast<std::chrono::seconds>(s.notBefore->time_since_epoch()).count()) : "-") + "," + W(s.slot);
}
std::string Def(const std::string &v, const std::string &def) { return v == def ? "<default>" : v; }

std::string dump(const AgentConfig &c)
{
    std::ostringstream o;
    o << "scope=" << (c.scope == Scope::User ? "user" : "system") << "\n";
    o << "stateDir=" << Def(S(c.stateDir), base::AppPaths::stateDir(c.scope)) << "\n";
    o << "policyRepo=" << c.policyRepo.toString() << " path=" << S(c.policyPath) << " ref=" << S(c.policyRef) << "\n";
    o << "publicKey=" << S(c.publicKey) << " machineId=" << Def(S(c.machineId), base::Platform::machineId()) << "\n";
    o << "hostGroups=" << L(c.hostGroups) << " platform=" << Def(S(c.platform), base::Platform::currentPlatformId()) << "\n";
    o << "source=" << S(c.source.kind) << " " << S(c.source.url) << " auth=" << S(c.source.authorization) << "\n";
    o << "report=" << S(c.report.url) << " token=" << S(c.report.token) << " state=" << B(c.report.state) << " telemetry=" << B(c.report.telemetry)
      << " identify=" << B(c.report.identify) << " commands=" << B(c.report.commands) << " label=" << S(c.report.label) << "\n";
    o << "external=" << B(c.externalInstallers.enabled) << " " << L(c.externalInstallers.products) << " " << L(c.externalInstallers.hosts) << " "
      << L(c.externalInstallers.licenses) << "\n";
    o << "keep=" << c.keepPackages << " undo=" << c.undoWindowHours << " interval=" << c.checkIntervalMinutes << " jitter=" << c.jitterPercent
      << " startup=" << c.startupDelayMs << " metered=" << B(c.deferOnMetered) << " maxBps=" << c.maxBytesPerSec << "\n";
    o << "window=" << W(c.maintenanceWindow) << " schedule=" << Sch(c.installSchedule) << " mode=" << S(c.installMode) << "\n";
    o << "proxy=" << (c.proxy ? std::to_string(int(c.proxy->type)) + " " + c.proxy->host + ":" + std::to_string(c.proxy->port) + " " + c.proxy->user + ":" + c.proxy->password : "-") << "\n";
    o << "ipc=" << Def(S(c.ipcName), base::AppPaths::ipcSocketName(c.scope)) << " github=" << c.github.apiBase << " token=" << c.github.token << "\n";
    o << "swap=" << S(c.swapHelper) << " restart=" << L(c.selfRestartCommand) << " stop=" << L(c.selfStopCommand) << " pid=" << c.selfAgentPid << "\n";
    for (const ProductConfig &p : c.products)
        o << "product " << S(p.name) << " repo=" << p.repo.toString() << " channel=" << S(p.channel) << " dir=" << S(p.installDir) << " tag=" << S(p.tagPrefix)
          << " health=" << L(p.healthCheck) << " healthMs=" << p.healthCheckTimeoutMs << " mode=" << S(p.installMode) << " schedule=" << Sch(p.installSchedule)
          << " self=" << B(p.self) << " confirm=" << p.selfConfirmMs << " swapTimeout=" << p.selfSwapTimeoutMs << "\n";
    return o.str();
}

const std::vector<std::pair<const char *, std::string>> &corpus()
{
    // The base keys a case sets itself are left out of the base (the Qt parser read the last of two the same).
    const auto c = [](const std::string &extra) {
        std::string b;
        const std::vector<std::string> base = {R"("policy_repo":"acme/policy")", R"("public_key":"KEY")", R"("machine_id":"m1")",
                                               R"("platform":"linux-x64")", R"("state_dir":"/s")", R"("ipc_name":"ipc")"};
        for (const std::string &kv : base) {
            const std::string key = kv.substr(0, kv.find(':') + 1);
            if (extra.find(key) == std::string::npos) b += (b.empty() ? "" : ",") + kv;
        }
        return "{" + b + (extra.empty() ? "" : "," + extra) + "}";
    };
    static const std::vector<std::pair<const char *, std::string>> cases = {
        {"minimal", c("")},
        {"defaults", R"({"policy_repo":"acme/policy","public_key":"KEY"})"},
        {"userScope", R"({"scope":"user","policy_repo":"acme/policy","public_key":"KEY"})"},
        {"badScope", c(R"("scope":"other")")},
        {"scopeNotString", c(R"("scope":3)")},
        {"notJson", "{"},
        {"rootArray", "[1,2]"},
        {"empty", ""},
        {"noKey", R"({"policy_repo":"acme/policy"})"},
        {"keyNotString", c(R"("public_key":5)")},
        {"badRepo", R"({"policy_repo":"acme","public_key":"KEY"})"},
        {"emptyStateDir", c(R"("state_dir":"")")},
        {"stateDirNumber", c(R"("state_dir":5)")},
        {"numbers", c(R"("keep_packages":0,"undo_window_hours":-3,"check_interval_minutes":0,"jitter_percent":90)")},
        {"numbersFraction", c(R"("keep_packages":2.5,"check_interval_minutes":1e10,"jitter_percent":"7","undo_window_hours":true)")},
        {"numbersNegJitter", c(R"("jitter_percent":-5,"keep_packages":7)")},
        {"maxBps", c(R"("max_bytes_per_sec":1048576.7)")},
        {"maxBpsNegative", c(R"("max_bytes_per_sec":-5)")},
        {"maxBpsString", c(R"("max_bytes_per_sec":"5")")},
        {"metered", c(R"("defer_on_metered":false)")},
        {"meteredNumber", c(R"("defer_on_metered":0)")},
        {"hostGroups", c(R"("host_groups":["a","b",3,""])")},
        {"hostGroupsNotArray", c(R"("host_groups":"a")")},
        {"modes", c(R"("install_mode":"ask")")},
        {"badMode", c(R"("install_mode":"later")")},
        {"modeNumber", c(R"("install_mode":1)")},
        {"window", c(R"("maintenance_window":{"start":"02:00","end":"05:00","days":["mon","sun"]})")},
        {"badWindow", c(R"("maintenance_window":{"start":"25:00","end":"05:00"})")},
        {"schedule", c(R"("install_schedule":{"days":["sat"],"at":"03:00","duration_minutes":60})")},
        {"badSchedule", c(R"("install_schedule":{"at":"x"})")},
        {"proxy", c(R"("proxy":"http://u:p%40w@proxy.example:3128")")},
        {"proxySocks", c(R"("proxy":"socks5://10.0.0.1:1080")")},
        {"badProxy", c(R"("proxy":"ftp://x")")},
        {"githubApi", c(R"("github_api":"https://GHE.Example.com/api/v3","github_token":"t0k")")},
        {"githubApiLocal", c(R"("github_api":"http://127.0.0.1:8080/")")},
        {"githubApiHttp", c(R"("github_api":"http://ghe.example.com")")},
        {"githubApiBad", c(R"("github_api":"not a url")")},
        {"swap", c(R"("swap_helper":"/x/updraft-swap","self_restart_command":["launchctl","kickstart"],"self_stop_command":["a",1])")},
        {"sourceHttps", c(R"("source":{"kind":"https","url":"HTTPS://Updates.Example.COM/base/","authorization":"Bearer x"})")},
        {"sourceFile", c(R"("source":{"kind":"https","url":"file:///srv/mirror"})")},
        {"sourceLocal", c(R"("source":{"kind":"https","url":"http://localhost:8080/x"})")},
        {"sourceHttp", c(R"("source":{"kind":"https","url":"http://updates.example.com/x"})")},
        {"sourceUserinfo", c(R"("source":{"kind":"https","url":"https://u:p@updates.example.com/"})")},
        {"sourceQuery", c(R"("source":{"kind":"https","url":"https://updates.example.com/?q=1"})")},
        {"sourceFragment", c(R"("source":{"kind":"https","url":"https://updates.example.com/#f"})")},
        {"sourceRelative", c(R"("source":{"kind":"https","url":"/srv/mirror"})")},
        {"sourceEmptyUrl", c(R"("source":{"kind":"https"})")},
        {"sourceAuthNewline", c(R"("source":{"kind":"https","url":"https://u.example.com","authorization":"a\nb"})")},
        {"sourceBadKind", c(R"("source":{"kind":"ftp"})")},
        {"sourceGithub", c(R"("source":{"kind":"github","url":"https://ignored.example.com"})")},
        {"sourceNotObject", c(R"("source":"https://x")")},
        {"sourceHttpsNoRepo", R"({"public_key":"KEY","source":{"kind":"https","url":"https://u.example.com"},"products":[{"name":"app"}]})"},
        {"report", c(R"("report":{"url":"https://fleet.example.com/r","token":"tok","state":false,"telemetry":true,"identify":true,"commands":true,"label":"Desk 1"})")},
        {"reportLocal", c(R"("report":{"url":"http://127.0.0.1:9000/r"})")},
        {"reportHttp", c(R"("report":{"url":"http://fleet.example.com/r"})")},
        {"reportUserinfo", c(R"("report":{"url":"https://a:b@fleet.example.com/r"})")},
        {"reportEmpty", c(R"("report":{})")},
        {"reportQuery", c(R"("report":{"url":"https://fleet.example.com/r?x=1"})")},
        {"reportLabelLong", c(R"("report":{"url":"https://f.example.com","label":"0123456789012345678901234567890123456789012345678901234567890"})")},
        {"reportLabel60", c(R"("report":{"url":"https://f.example.com","label":"012345678901234567890123456789012345678901234567890123456789"})")},
        {"reportLabelEmoji", c(R"("report":{"url":"https://f.example.com","label":"0123456789012345678901234567890123456789012345678901234567😀"})")},
        {"reportLabelNewline", c(R"("report":{"url":"https://f.example.com","label":"a\nb"})")},
        {"reportTokenNewline", c(R"("report":{"url":"https://f.example.com","token":"a\rb"})")},
        {"reportBoolsAsNumbers", c(R"("report":{"url":"https://f.example.com","state":0,"telemetry":1})")},
        {"external", c(R"("external_installers":{"enabled":true,"products":["acme-app","b.c_d"],"hosts":["Downloads.Example.COM"],"licenses":["EULA 2"]})")},
        {"externalBadProduct", c(R"("external_installers":{"products":["a b"]})")},
        {"externalBadHost", c(R"("external_installers":{"hosts":["https://x"]})")},
        {"externalEmptyLicence", c(R"("external_installers":{"licenses":[""]})")},
        {"externalLongLicence", c(R"("external_installers":{"licenses":[")" + std::string(121, 'x') + R"("]})")},
        {"externalLicence120", c(R"("external_installers":{"licenses":[")" + std::string(120, 'x') + R"("]})")},
        {"externalProductNumber", c(R"("external_installers":{"products":[5]})")},
        {"products", c(R"("products":[{"name":"app","repo":"acme/app","channel":"beta","install_dir":"/opt/app","tag_prefix":"","health_check":["/bin/true","x"],"health_check_timeout_ms":5000,"install_mode":"download-only","install_schedule":{"at":"04:00"},"self":true,"self_confirm_ms":100,"self_swap_timeout_ms":200}])")},
        {"productDefaults", c(R"("products":[{"name":"app","repo":"acme/app"}])")},
        {"productSelfTimeouts", c(R"("products":[{"name":"app","repo":"acme/app","self_confirm_ms":0,"self_swap_timeout_ms":99999999}])")},
        {"productNoName", c(R"("products":[{"repo":"acme/app"}])")},
        {"productBadRepo", c(R"("products":[{"name":"app","repo":"acme"}])")},
        {"productNotObject", c(R"("products":["app"])")},
        {"productBadMode", c(R"("products":[{"name":"app","repo":"acme/app","install_mode":"x"}])")},
        {"productBadSchedule", c(R"("products":[{"name":"app","repo":"acme/app","install_schedule":{"days":["xyz"]}}])")},
        {"productStaticBadName", R"({"public_key":"KEY","source":{"kind":"https","url":"https://u.example.com"},"products":[{"name":"a/b"}]})"},
        {"productHealthTimeoutFraction", c(R"("products":[{"name":"app","repo":"acme/app","health_check_timeout_ms":1.5}])")},
        {"externalTrailingNewline", c(R"("external_installers":{"products":["acme\n"],"hosts":["x.example.com\n"]})")},
        {"duplicateKey", c(R"("keep_packages":2,"keep_packages":5)")},
        {"labelEmoji61", c(R"("report":{"url":"https://f.example.com","label":"01234567890123456789012345678901234567890123456789012345678😀"})")},
        {"urlSpace", c(R"("source":{"kind":"https","url":"https://u.example.com/a b"})")},
        {"urlPort", c(R"("source":{"kind":"https","url":"https://u.example.com:443/a"})")},
        {"unknownKeys", c(R"("whatever":[1,2,{"x":null}])")},
        {"nullValues", c(R"("policy_path":null,"policy_ref":null,"channel":null)")},
        {"policyPathRef", c(R"("policy_path":"p/c.json","policy_ref":"release")")},
    };
    return cases;
}

// Either parser signature (the Qt one before the port, the std one after).
template <class C = AgentConfig>
std::string result(const std::string &json)
{
    std::optional<C> c;
    std::string err;
    if constexpr (requires(std::string *e) { C::fromJson(std::string(), e); }) {
        std::string qerr;
        c = C::fromJson(json, &qerr);
        err = qerr;
    } else {
        c = C::fromJson(json, &err);
    }
    return c ? dump(*c) : "ERROR: " + err + "\n";
}

// Where the std parser deliberately differs from the Qt one: the result it gives instead.
const std::map<std::string, std::string> &stricter()
{
    static const std::map<std::string, std::string> m = {
        // duplicate keys are an error, not "the last one wins"
        {"duplicateKey", "ERROR: config is not valid JSON: duplicate key at byte 158\n"},
        // the JSON error text is base::Json's
        {"empty", "ERROR: config is not valid JSON: unexpected end of input at byte 0\n"},
        {"notJson", "ERROR: config is not valid JSON: expected a string key at byte 1\n"},
        // a name or host with a trailing newline is not a name ($ in the old pattern matched before a final newline)
        {"externalTrailingNewline", "ERROR: external_installers.products must be product names\n"},
        // a URL with a space is refused, not percent-encoded
        {"urlSpace", "ERROR: source.url must be an https URL (or file:/// for a local mirror), without ?query or #fragment\n"},
    };
    return m;
}

std::string all()
{
    std::string out;
    for (const auto &[name, json] : corpus()) out += "== " + std::string(name) + "\n" + result(json);
    return out;
}

std::map<std::string, std::string> sections(const std::string &text)
{
    std::map<std::string, std::string> m;
    std::istringstream in(text);
    std::string line, name;
    while (std::getline(in, line)) {
        if (line.rfind("== ", 0) == 0) { name = line.substr(3); m[name]; continue; }
        m[name] += line + "\n";
    }
    return m;
}
} // namespace

class TstAgentConfig {
public:
    // Off unless it is asked for by name: report.telemetry does not bring it along.
    void postureIsItsOwnOptIn()
    {
        const auto posture = [](const std::string &extra) {
            std::string why;
            const auto cfg = AgentConfig::fromJson(R"({"policy_repo":"a/b","public_key":"k","report":{"url":"https://f.example.com")" + extra + "}}", &why);
            REQUIRE_MESSAGE(cfg, why.c_str());
            return cfg->report.posture;
        };
        REQUIRE(!posture(""));
        REQUIRE(!posture(R"(,"telemetry":true,"identify":true)"));
        REQUIRE(!posture(R"(,"posture":"yes")"));
        REQUIRE(posture(R"(,"posture":true)"));
    }

    void matchesTheGolden()
    {
        if (const std::string out = ::updraft::test::Env::get("UPDRAFT_WRITE_GOLDEN"); !out.empty()) {
            std::ofstream(out, std::ios::binary) << all();
            UPDRAFT_SKIP("golden written");
        }
        ::updraft::test::File f(std::string(UPDRAFT_SOURCE_DIR "/tests/agent/data/agent_config.golden"));
        REQUIRE(f.open(::updraft::test::File::ReadOnly));
        const auto want = sections(f.readAll());
        const auto got = sections(all());
        UPDRAFT_COMPARE(got.size(), want.size());
        std::string diff;
        for (const auto &[name, text] : want) {
            const std::string expected = stricter().count(name) ? stricter().at(name) : text;
            if (!got.count(name) || got.at(name) != expected) diff += "== " + name + "\nwant:\n" + expected + "got:\n" + (got.count(name) ? got.at(name) : "(missing)\n");
        }
        REQUIRE_MESSAGE(diff.empty(), diff.c_str());
    }
    // A host written in Unicode is kept in the ASCII form a URL carries; look-alikes and broken names are refused.
    void externalHostsInternational()
    {
        const auto hosts = [](const std::string &list) {
            std::string err;
            const auto c = AgentConfig::fromJson(R"({"policy_repo":"acme/policy","public_key":"KEY","machine_id":"m1","platform":"linux-x64",)"
                                                 R"("state_dir":"/s","ipc_name":"ipc","external_installers":{"hosts":)" + list + "}}", &err);
            return c ? L(c->externalInstallers.hosts) : "ERROR: " + err;
        };
        UPDRAFT_COMPARE(hosts("[\"B\u00dccher.de\",\"xn--bcher-kva.example\",\"Download.Qt.io\"]"), std::string("[xn--bcher-kva.de|xn--bcher-kva.example|download.qt.io]"));
        const std::string refused = "ERROR: external_installers.hosts must be host names (no scheme, port or path)";
        UPDRAFT_COMPARE(hosts("[\"a\u200bb.example\"]"), refused);   // zero-width space: a look-alike of ab.example
        UPDRAFT_COMPARE(hosts("[\"b\u00fccher.de/x\"]"), refused);
    }

    // command_keys and require_cosign fail closed: present and wrong never means "the publisher key alone".
    void commandKeysFailClosed()
    {
        const auto read = [](const std::string &extra, std::string *err) {
            return AgentConfig::fromJson(R"({"policy_repo":"acme/policy","public_key":"KEY","machine_id":"m1","platform":"linux-x64")" + extra + "}", err);
        };
        std::string err;
        const auto none = read("", &err);
        REQUIRE((none && none->commandKeys.empty()));
        const std::string a(43, 'A'), b = std::string(42, 'A') + "E";   // 32 zero bytes, and another key
        const std::string two = R"([{"key":")" + a + R"(=","label":"Alex","actions":["run-script"]},{"key":")" + b + R"(=","actions":["run-script","job"]}])";
        const auto c = read(R"(,"require_cosign":["run-script"],"command_keys":)" + two, &err);
        REQUIRE_MESSAGE(c, err);
        UPDRAFT_COMPARE(c->commandKeys.keys().size(), std::size_t(2));
        REQUIRE(c->commandKeys.needsCosign(fleet::CommandAction::RunScript));
        const std::vector<std::pair<std::string, std::string>> bad = {
            {R"(,"command_keys":{})", "must be a list"}, {R"(,"command_keys":null)", "must be a list"}, {R"(,"command_keys":[])", "is empty"},
            {R"(,"command_keys":"KEY")", "must be a list"}, {R"(,"require_cosign":["run-script"])", "needs two keys"},
            {R"(,"require_cosign":"run-script","command_keys":)" + two, "must be a list"}, {R"(,"require_cosign":["job"],"command_keys":)" + two, "job needs two keys"},
            {R"(,"require_cosign":["reboot"],"command_keys":)" + two, "unknown action"},
        };
        for (const auto &[extra, expect] : bad) {
            REQUIRE_MESSAGE(!read(extra, &err), extra);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
    }

    // os_packages is off until the owner turns it on; the allow list holds names or "*", removal needs its own yes.
    void osPackagesGate()
    {
        const auto read = [](const std::string &extra, std::string *err) {
            return AgentConfig::fromJson(R"({"policy_repo":"acme/policy","public_key":"KEY","machine_id":"m1","platform":"linux-x64",)"
                                         R"("state_dir":"/s","ipc_name":"ipc")" + extra + "}", err);
        };
        std::string err;
        auto c = read("", &err);
        REQUIRE(c);
        REQUIRE(!c->osPackages.enabled);
        REQUIRE(!c->osPackages.allows("htop"));
        REQUIRE(!c->guestTools.autoInstall);
        c = read(R"(,"os_packages":{"enabled":true,"allow":["htop","open-vm-tools"],"timeout_minutes":5},"guest_tools":{"auto":true})", &err);
        REQUIRE_MESSAGE(c, err);
        REQUIRE(c->osPackages.allows("htop"));
        REQUIRE(!c->osPackages.allows("curl"));
        REQUIRE(!c->osPackages.remove);
        REQUIRE(!c->osPackages.upgrade);   // "*" is not a yes to upgrading everything
        REQUIRE(read(R"(,"os_packages":{"enabled":true,"upgrade":true})", &err)->osPackages.upgrade);
        REQUIRE(!c->osUpdates.enabled);     // package updates are no yes to the system's own
        const auto up = read(R"(,"os_updates":{"enabled":true,"timeout_minutes":30})", &err);
        REQUIRE_MESSAGE(up, err);
        REQUIRE((up->osUpdates.enabled && up->osUpdates.timeoutMinutes == 30 && !up->osPackages.enabled));
        UPDRAFT_COMPARE(c->osPackages.manager, std::string("auto"));
        UPDRAFT_COMPARE(c->osPackages.timeoutMinutes, 5);
        REQUIRE(c->guestTools.autoInstall);
        c = read(R"(,"os_packages":{"enabled":true,"allow":["*"]})", &err);
        REQUIRE(c->osPackages.allows("anything"));
        const std::vector<std::pair<std::string, std::string>> bad = {
            {R"(,"os_updates":{"timeout_minutes":0})", "os_updates.timeout_minutes must be"},
            {R"(,"os_packages":{"manager":"pacman"})", "os_packages.manager must be"},
            {R"(,"os_packages":{"allow":["-o"]})", "os_packages.allow must list package names"},
            {R"(,"os_packages":{"allow":["a b"]})", "os_packages.allow must list package names"},
            {R"(,"os_packages":{"timeout_minutes":0})", "os_packages.timeout_minutes must be 1 to 1440"},
        };
        for (const auto &[extra, expect] : bad) {
            REQUIRE_MESSAGE(!read(extra, &err), extra);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
        // a package product: kept apart from the release products, and only for a package the owner allows
        const std::string gateOn = R"(,"os_packages":{"enabled":true,"allow":["open-vm-tools"]})";
        c = read(gateOn + R"(,"products":[{"name":"vm-tools","package":{"name":"open-vm-tools"},"health_check":["/usr/bin/vmware-toolbox-cmd","-v"]}])", &err);
        REQUIRE_MESSAGE(c, err);
        REQUIRE(c->products.empty());
        UPDRAFT_COMPARE(c->packageProducts.size(), std::size_t(1));
        UPDRAFT_COMPARE(c->packageProducts[0].package, std::string("open-vm-tools"));
        UPDRAFT_COMPARE(c->packageProducts[0].healthCheck.size(), std::size_t(2));
        const std::vector<std::pair<std::string, std::string>> badProducts = {
            {R"(,"products":[{"name":"t","package":{"name":"open-vm-tools"}}])", "os_packages must be on and allow open-vm-tools"},
            {gateOn + R"(,"products":[{"name":"t","package":{"name":"curl"}}])", "os_packages must be on and allow curl"},
            {gateOn + R"(,"products":[{"name":"t","package":{"name":"-x"}}])", "package.name must be a package name"},
            {gateOn + R"(,"products":[{"name":"t","repo":"a/b","package":{"name":"open-vm-tools"}}])", "has no repo"},
            {gateOn + R"(,"products":[{"name":"t","package":{"name":"open-vm-tools"}},{"name":"t","repo":"a/b"}])", "cannot share a name"},
        };
        for (const auto &[extra, expect] : badProducts) {
            REQUIRE_MESSAGE(!read(extra, &err), extra);
            REQUIRE_MESSAGE(err.find(expect) != std::string::npos, err);
        }
    }
};

UPDRAFT_CASE(TstAgentConfig, postureIsItsOwnOptIn)
UPDRAFT_CASE(TstAgentConfig, matchesTheGolden)
UPDRAFT_CASE(TstAgentConfig, externalHostsInternational)
UPDRAFT_CASE(TstAgentConfig, commandKeysFailClosed)
UPDRAFT_CASE(TstAgentConfig, osPackagesGate)
