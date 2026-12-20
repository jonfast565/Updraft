// The boot server role: its config checks, the files it writes (dnsmasq, iPXE, answer files), and the server itself
// on 127.0.0.1 without dnsmasq: one-shot installs, file checks, expiry, replacement and resuming after a restart.
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/BootServer.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"

#include "Files.h"
#include "Sockets.h"
#include "Test.h"
#include "TestLoop.h"
#include "Utility.h"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using fleet::BootProfile;

namespace {

std::string sha(const std::string &s) { return base::Crypto::sha256Hex(s); }

// One raw GET; the whole answer (the server closes after it). The waits run the test loop, where the routes answer.
std::string get(std::uint16_t port, const std::string &path, const std::string &method = "GET")
{
    test::TcpSocket s;
    s.connectToHost(std::string("127.0.0.1"), port);
    if (!s.waitForConnected(5000)) return {};
    s.write(method + " " + path + " HTTP/1.1\r\nHost: x\r\n\r\n");
    std::string answer;
    test::ElapsedTimer t;
    t.start();
    while (s.state() == test::TcpSocket::ConnectedState && t.elapsed() < 10000) {
        test::Wait::pump(std::chrono::milliseconds(10));
        if (s.waitForReadyRead(10)) answer += s.readAll();
    }
    return answer + s.readAll();
}
int status(const std::string &a) { return a.size() > 12 ? std::stoi(a.substr(9, 3)) : 0; }
std::string body(const std::string &a) { return a.substr(a.find("\r\n\r\n") + 4); }

NetbootConfig lab()
{
    NetbootConfig c;
    c.enabled = true;
    c.dhcp = NetbootConfig::Dhcp::None;
    c.interfaceName = "lo0";
    c.address = "127.0.0.1";
    c.serveAs = "10.0.2.2";
    c.httpPort = 0;
    return c;
}

// A boot server on 127.0.0.1 with a downloads folder holding a kernel and an initrd, and what it reported.
struct Rig {
    test::TempDir downloads, state;
    const std::string kernel = "kernel bytes " + std::string(70000, 'k'), initrd = "initrd bytes " + std::string(90000, 'i');
    std::vector<std::string> lines;
    std::optional<std::string> outcome, code;
    std::string saved;
    std::int64_t lastSeq = 0;
    std::unique_ptr<BootServer> server;

    Rig()
    {
        test::TestLoop::install();
        base::Fs::writeFileAtomic(downloads.filePath("vmlinuz"), kernel);
        base::Fs::writeFileAtomic(downloads.filePath("initrd.gz"), initrd);
    }
    BootServer &make(NetbootConfig c = lab())
    {
        c.workDir = state.filePath("netboot");
        BootServer::Options o;
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = downloads.path();
        o.runDnsmasq = false;
        BootServer::Host h;
        h.chunk = [this](const std::string &, const ScriptChunk &ch) { lines.push_back(ch.data); lastSeq = ch.seq; };
        h.result = [this](const std::string &, const std::string &o_, const std::string &c_, const std::string &) { outcome = o_; code = c_; };
        h.save = [this](const std::string &p) { saved = p; };
        server = std::make_unique<BootServer>(test::TestLoop::loop(), c, o, h);
        return *server;
    }
    BootProfile profile(const std::string &mac, const std::string &host) const
    {
        BootProfile b;
        b.mac = mac;
        b.hostname = host;
        b.kind = BootProfile::Kind::Debian;
        b.kernel = {"vmlinuz", sha(kernel)};
        b.initrd = {"initrd.gz", sha(initrd)};
        b.config = "d-i netcfg/get_hostname string {{hostname}}\nd-i preseed/late_command string wget -q -O- {{done_url}}\n";
        return b;
    }
    fleet::Netboot two() const
    {
        fleet::Netboot n;
        n.profiles = {profile("52:54:00:00:00:01", "web01"), profile("52:54:00:00:00:02", "web02")};
        return n;
    }
    bool verified() { return test::Wait::waitFor([&] { return server->plan() && server->plan()->verified; }, 10000); }
    std::string output() const
    {
        std::string s;
        for (const auto &l : lines) s += l;
        return s;
    }
    std::string token(int i) const { return server->plan()->tokens[std::size_t(i)]; }
};

} // namespace

class TstNetboot {
public:
    void readsTheOwnersSettings()
    {
        const auto read = [](const std::string &json, std::string *why) {
            NetbootConfig c;
            const auto o = base::Json::parse(json);
            REQUIRE(o);
            return NetbootConfig::read(*o, "/var/lib/updraft", &c, why) ? std::optional(c) : std::nullopt;
        };
        std::string why;
        const std::string good = R"({"enabled":true,"interface":"bridge100","address":"10.20.0.1","dhcp_range":["10.20.0.100","10.20.0.199"],
                                     "ipxe":{"bios":{"name":"undionly.kpxe","sha256":")" + std::string(64, 'a') + R"("}}})";
        const auto c = read(good, &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->router, std::string("10.20.0.1"));   // the host routes the lab network out
        UPDRAFT_COMPARE(c->dns, std::vector<std::string>{"10.20.0.1"});
        UPDRAFT_COMPARE(c->serveAs, std::string("10.20.0.1"));
        UPDRAFT_COMPARE(c->workDir, std::string("/var/lib/updraft-netboot"));   // beside the private state folder
        REQUIRE(read(R"({"enabled":false,"interface":""})", &why));   // off: nothing else is read
        const std::vector<std::pair<std::string, std::string>> bad = {
            {R"("interface":"bridge100; rm")", "netboot.interface"},
            {R"("address":"10.20.0.300")", "netboot.address"},
            {R"("netmask":"255.0.255.0")", "netboot.netmask"},
            {R"("dhcp_range":["10.20.1.100","10.20.1.199"])", "dhcp_range"},
            {R"("dhcp_range":["10.20.0.199","10.20.0.100"])", "dhcp_range"},
            {R"("dhcp_range":["10.20.0.1","10.20.0.199"])", "must not include"},
            {R"("router":"192.168.1.1")", "netboot.router"},
            {R"("dns":["one.one.one.one"])", "netboot.dns"},
            {R"("lease_minutes":1)", "lease_minutes"},
            {R"("dnsmasq":"dnsmasq")", "absolute"},
            {R"("dhcp":"isc")", "netboot.dhcp"},
            {R"("ipxe":{})", "netboot.ipxe"},
            {R"("ipxe":{"efi":{"name":"../ipxe.efi","sha256":")" + std::string(64, 'a') + R"("}})", "netboot.ipxe"},
        };
        for (const auto &[override_, expect] : bad) {
            auto o = *base::Json::parse(good);
            const auto patch = *base::Json::parse("{" + override_ + "}");
            for (const auto &[k, v] : patch.object()) o.set(k, v);
            REQUIRE(!read(o.dump(), &why));
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }
        // another DHCP server (the hypervisor's): no range and no iPXE pins needed
        REQUIRE_MESSAGE(read(R"({"enabled":true,"dhcp":"none","interface":"lo0","address":"127.0.0.1","serve_as":"10.0.2.2"})", &why), why);
        UPDRAFT_COMPARE(Ipv4::text(*Ipv4::parse("10.20.0.255")), std::string("10.20.0.255"));
        for (const char *badIp : {"10.20.0", "10.20.0.1.2", "010.1.1.1", "1.1.1.256", "1..1.1", " 1.1.1.1"}) REQUIRE(!Ipv4::parse(badIp));
        const std::string agent = R"({"scope":"system","public_key":"x","source":{"kind":"https","url":"https://u.example.com"},"netboot":)";
        std::string err;
        auto cfg = AgentConfig::fromJson(agent + R"({"enabled":true,"interface":"x"}})", &err);
        REQUIRE(!cfg);
        REQUIRE_MESSAGE(err.find("netboot.") != std::string::npos, err);
    }

    void writesDnsmasqAndIpxeFiles()
    {
        NetbootConfig c;
        c.enabled = true;
        c.interfaceName = "bridge100";
        c.address = c.serveAs = c.router = "10.20.0.1";
        c.rangeFirst = "10.20.0.100";
        c.rangeLast = "10.20.0.199";
        c.dns = {"10.20.0.1", "1.1.1.1"};
        c.ipxeBios = {"undionly.kpxe", std::string(64, 'a')};
        c.ipxeEfi = {"ipxe.efi", std::string(64, 'b')};
        const std::string conf = BootFiles::dnsmasqConfig(c, {"/s/hosts", "/s/tftp", "/s/leases", "/s/pid"});
        for (const char *want : {"port=0\n", "interface=bridge100\nbind-interfaces\n", "dhcp-range=10.20.0.100,10.20.0.199,255.255.255.0,60m\n",
                                 "dhcp-option=option:router,10.20.0.1\n", "dhcp-option=option:dns-server,10.20.0.1,1.1.1.1\n",
                                 "dhcp-hostsfile=/s/hosts\n", "enable-tftp\ntftp-root=/s/tftp\n", "dhcp-match=set:efi64,option:client-arch,7\n",
                                 "dhcp-match=set:efi64,option:client-arch,9\n", "dhcp-userclass=set:ipxe,iPXE\n",
                                 "dhcp-boot=tag:!ipxe,tag:!efi64,undionly.kpxe\n", "dhcp-boot=tag:!ipxe,tag:efi64,ipxe.efi\n",
                                 "dhcp-boot=tag:ipxe,http://10.20.0.1:8069/boot.ipxe\n", "log-facility=-\n"})
            REQUIRE_MESSAGE(conf.find(want) != std::string::npos, want);
        // with dnsmasq installed, it reads the file as valid (it is never started here)
        const std::string dnsmasq = base::Fs::existsAny("/opt/homebrew/sbin/dnsmasq") ? "/opt/homebrew/sbin/dnsmasq"
                                  : base::Fs::existsAny("/usr/sbin/dnsmasq")          ? "/usr/sbin/dnsmasq" : "";
        if (!dnsmasq.empty()) {
            test::TempDir dir;
            base::Fs::writeFileAtomic(dir.filePath("dnsmasq.conf"), conf);
            const auto r = base::Process::run(dnsmasq, {"--test", "--conf-file=" + dir.filePath("dnsmasq.conf")});
            REQUIRE_MESSAGE(r.ok(), r.output);
        }
        fleet::Netboot n;
        n.profiles.resize(1);
        n.profiles[0].mac = "52:54:00:aa:bb:cc";
        n.profiles[0].hostname = "web01";
        UPDRAFT_COMPARE(BootFiles::hostsFile(n), std::string("52:54:00:aa:bb:cc,web01\n"));
        REQUIRE(BootFiles::chainScript(c).find("chain http://10.20.0.1:8069/boot/${netX/mac:hexhyp}.ipxe") != std::string::npos);
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("52-54-00-AA-BB-CC"), std::string("52:54:00:aa:bb:cc"));
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("52-54-00-aa-bb"), std::string());
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("../../etc/passwd"), std::string());
        const auto lease = BootFiles::leaseFromLog("dnsmasq-dhcp[81]: 2743 DHCPACK(bridge100) 10.20.0.150 52:54:00:12:34:56 web01");
        REQUIRE(lease);
        UPDRAFT_COMPARE(lease->address, std::string("10.20.0.150"));
        UPDRAFT_COMPARE(lease->mac, std::string("52:54:00:12:34:56"));
        UPDRAFT_COMPARE(lease->hostname, std::string("web01"));
        REQUIRE(BootFiles::leaseFromLog("dnsmasq-dhcp: DHCPACK(br0) 10.20.0.151 52:54:00:12:34:57"));
        REQUIRE(!BootFiles::leaseFromLog("dnsmasq-dhcp: DHCPDISCOVER(br0) 52:54:00:12:34:57"));
        REQUIRE(!BootFiles::leaseFromLog("dnsmasq-dhcp: DHCPACK(br0) 10.20.0.151 not-a-mac"));
    }

    // Only a verified, unexpired, unfinished profile installs; everything else boots locally. Each kind gets its args.
    void bootScriptsInstallOnceThenBootLocally()
    {
        NetbootConfig c = lab();
        c.httpPort = 8069;
        Rig rig;
        fleet::Netboot n = rig.two();
        n.profiles[1].kind = BootProfile::Kind::Ubuntu;
        n.profiles[1].iso = {"live.iso", std::string(64, 'c')};
        n.profiles[1].cmdline = "console=ttyS0";
        const auto now = base::Time::now();
        NetbootPlan plan = NetbootPlan::make("cmd-1", now + std::chrono::hours(1), n);
        const std::string local = BootFiles::localBootScript();
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now), local);   // files not checked yet
        plan.verified = true;
        const std::string debian = BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now);
        REQUIRE(debian.find("kernel http://10.0.2.2:8069/f/vmlinuz initrd=initrd.gz auto=true priority=critical url=http://10.0.2.2:8069/c/" +
                            plan.tokens[0] + "/preseed.cfg hostname=web01") != std::string::npos);
        REQUIRE(debian.find("initrd http://10.0.2.2:8069/f/initrd.gz\nboot\n") != std::string::npos);
        const std::string ubuntu = BootFiles::bootScript(c, &plan, "52:54:00:00:00:02", now);
        REQUIRE(ubuntu.find("url=http://10.0.2.2:8069/f/live.iso cloud-config-url=/dev/null autoinstall ds=nocloud-net;s=http://10.0.2.2:8069/c/" + plan.tokens[1] +
                            "/ console=ttyS0") != std::string::npos);
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:99", now), local);   // not listed
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now + std::chrono::hours(2)), local);   // expired
        plan.steps[0] = NetbootPlan::Step::Done;
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now), local);
        REQUIRE(local.find("iseq ${platform} efi && exit ||") != std::string::npos);
        REQUIRE(local.find("sanboot --no-describe --drive 0x80") != std::string::npos);
        BootProfile rhel = n.profiles[0];
        rhel.kind = BootProfile::Kind::Rhel;
        rhel.cmdline = "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/";
        UPDRAFT_COMPARE(BootFiles::kernelArgs(c, rhel, "t"), std::string("ip=dhcp inst.ks=http://10.0.2.2:8069/c/t/ks.cfg ") + rhel.cmdline);
        // answer files
        const auto pre = BootFiles::answerFile(c, n.profiles[0], plan.tokens[0], "preseed.cfg");
        REQUIRE(pre);
        REQUIRE(pre->find("get_hostname string web01\n") != std::string::npos);
        REQUIRE(pre->find("wget -q -O- http://10.0.2.2:8069/done/" + plan.tokens[0]) != std::string::npos);
        REQUIRE(!BootFiles::answerFile(c, n.profiles[0], plan.tokens[0], "ks.cfg"));
        REQUIRE(!BootFiles::answerFile(c, n.profiles[0], plan.tokens[0], "../hosts"));
        const auto meta = BootFiles::answerFile(c, n.profiles[1], plan.tokens[1], "meta-data");
        REQUIRE(meta);
        REQUIRE(meta->find("local-hostname: web02\n") != std::string::npos);
        REQUIRE(BootFiles::answerFile(c, n.profiles[1], plan.tokens[1], "user-data"));
        // the saved plan reads back; a damaged one is dropped
        plan.steps[1] = NetbootPlan::Step::Config;
        plan.seq = 7;
        const auto back = NetbootPlan::fromJson(plan.toJson());
        REQUIRE(back);
        UPDRAFT_COMPARE(back->tokens, plan.tokens);
        UPDRAFT_COMPARE(int(back->steps[1]), int(NetbootPlan::Step::Config));
        UPDRAFT_COMPARE(back->seq, std::int64_t(7));
        auto broken = plan.toJson();
        broken.set("tokens", base::Json::Array{"short", "x"});
        REQUIRE(!NetbootPlan::fromJson(broken));
    }

    // The whole round: chain, boot script, kernel, config, done; the next boot is local and the command is applied.
    void servesAnInstallOnceAndReportsIt()
    {
        Rig rig;
        BootServer &s = rig.make();
        REQUIRE_MESSAGE(s.start().empty(), s.problemDetail());
        const auto port = s.port();
        UPDRAFT_COMPARE(status(get(port, "/f/vmlinuz")), 404);   // nothing listed yet
        s.setPlan("cmd-7", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        const std::string chain = get(port, "/boot.ipxe");
        REQUIRE(body(chain).find("chain http://10.0.2.2:") != std::string::npos);
        const std::string script = body(get(port, "/boot/52-54-00-00-00-01.ipxe"));
        REQUIRE_MESSAGE(script.find("kernel http://10.0.2.2:") != std::string::npos, script);
        REQUIRE(body(get(port, "/f/vmlinuz")) == rig.kernel);
        const std::string part = get(port, "/f/initrd.gz");
        REQUIRE(body(part) == rig.initrd);
        UPDRAFT_COMPARE(status(get(port, "/f/other.iso")), 404);
        UPDRAFT_COMPARE(status(get(port, "/f/..%2Fhosts")), 404);
        const std::string config = body(get(port, "/c/" + rig.token(0) + "/preseed.cfg"));
        REQUIRE(config.find("get_hostname string web01") != std::string::npos);
        UPDRAFT_COMPARE(status(get(port, "/c/" + std::string(32, '0') + "/preseed.cfg")), 404);
        UPDRAFT_COMPARE(status(get(port, "/done/" + std::string(32, '0'))), 404);
        UPDRAFT_COMPARE(status(get(port, "/done/" + rig.token(0), "POST")), 200);
        REQUIRE(!rig.outcome);   // web02 has not finished
        UPDRAFT_COMPARE(body(get(port, "/boot/52-54-00-00-00-01.ipxe")), BootFiles::localBootScript());
        UPDRAFT_COMPARE(body(get(port, "/boot/52-54-00-00-00-77.ipxe")), BootFiles::localBootScript());
        UPDRAFT_COMPARE(status(get(port, "/done/" + rig.token(1))), 200);
        REQUIRE(test::Wait::waitFor([&] { return rig.outcome.has_value(); }, 5000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("applied"));
        UPDRAFT_COMPARE(rig.saved, std::string());   // the plan is gone with its command
        UPDRAFT_COMPARE(status(get(port, "/f/vmlinuz")), 404);
        const std::string out = rig.output();
        for (const char *want : {"2 machine(s) to install: web01, web02", "files checked; 2 machine(s) install", "web01: network boot: installing",
                                 "web01: the installer fetched preseed.cfg", "web01: the installer reports it finished", "every machine finished"})
            REQUIRE_MESSAGE(out.find(want) != std::string::npos, out);
        REQUIRE(out.find("52:54:00") == std::string::npos);   // no MACs unless the owner asks for them
    }

    void aFileThatDoesNotMatchFailsTheCommand()
    {
        Rig rig;
        BootServer &s = rig.make();
        REQUIRE(s.start().empty());
        fleet::Netboot n = rig.two();
        n.profiles[1].initrd.sha256 = std::string(64, 'f');
        s.setPlan("cmd-8", base::Time::now() + std::chrono::hours(1), n);
        REQUIRE(test::Wait::waitFor([&] { return rig.outcome.has_value(); }, 10000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("failed"));
        UPDRAFT_COMPARE(*rig.code, std::string("file"));
        UPDRAFT_COMPARE(body(get(s.port(), "/boot/52-54-00-00-00-01.ipxe")), BootFiles::localBootScript());
        fleet::Netboot missing = rig.two();
        missing.profiles[0].kernel.name = "absent-kernel";
        UPDRAFT_COMPARE(s.refusal(missing), std::string("file"));
        UPDRAFT_COMPARE(s.refusal(rig.two()), std::string());
    }

    // Unknown is never pass: machines that never called back fail the command when it expires.
    void anUnansweredInstallTimesOut()
    {
        Rig rig;
        BootServer &s = rig.make();
        REQUIRE(s.start().empty());
        s.setPlan("cmd-9", base::Time::now() + std::chrono::milliseconds(1500), rig.two());
        REQUIRE(rig.verified());
        REQUIRE(status(get(s.port(), "/done/" + rig.token(0))) == 200);
        const std::string tokenOfWeb02 = rig.token(1);
        REQUIRE(test::Wait::waitFor([&] { return rig.outcome.has_value(); }, 5000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("failed"));
        UPDRAFT_COMPARE(*rig.code, std::string("timeout"));
        REQUIRE(rig.output().find("web02: no word from its installer") != std::string::npos);
        UPDRAFT_COMPARE(status(get(s.port(), "/done/" + tokenOfWeb02)), 404);   // too late
    }

    void aNewCommandReplacesTheOldOneAndAnEmptyOneClears()
    {
        Rig rig;
        BootServer &s = rig.make();
        REQUIRE(s.start().empty());
        s.setPlan("cmd-10", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        s.setPlan("cmd-11", base::Time::now() + std::chrono::hours(1), {});
        REQUIRE(test::Wait::waitFor([&] { return rig.outcome.has_value(); }, 5000));
        UPDRAFT_COMPARE(*rig.code, std::string(""));   // the empty one, applied: it cleared the set
        REQUIRE(rig.output().find("replaced by command cmd-11") != std::string::npos);
        REQUIRE(rig.output().find("boot profiles cleared") != std::string::npos);
        REQUIRE(!s.plan());
    }

    // After a restart the saved plan is served again, done machines stay done, and the output goes on numbering.
    void aRestartPicksThePlanUpAgain()
    {
        Rig rig;
        rig.make();
        REQUIRE(rig.server->start().empty());
        rig.server->setPlan("cmd-12", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        REQUIRE(status(get(rig.server->port(), "/done/" + rig.token(0))) == 200);
        REQUIRE(test::Wait::waitFor([&] { return rig.lastSeq >= 1; }, 5000));
        const std::string saved = rig.saved;
        const std::int64_t seqBefore = rig.lastSeq;
        rig.server.reset();
        rig.lines.clear();
        BootServer &again = rig.make();
        REQUIRE(again.start().empty());
        again.resume(*NetbootPlan::fromJson(*base::Json::parse(saved)));
        REQUIRE(rig.verified());
        UPDRAFT_COMPARE(body(get(again.port(), "/boot/52-54-00-00-00-01.ipxe")), BootFiles::localBootScript());
        REQUIRE(body(get(again.port(), "/boot/52-54-00-00-00-02.ipxe")).find("kernel ") != std::string::npos);
        REQUIRE(test::Wait::waitFor([&] { return rig.lastSeq > seqBefore; }, 5000));
        REQUIRE(rig.output().find("resumed after a restart") != std::string::npos);
    }

    // The checks before serving: a DHCP server needs the system agent, and the address must be on the interface.
    void refusesWhatItCannotServe()
    {
        Rig rig;
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        BootServer &s = rig.make(c);
        BootServer::Options o;   // runDnsmasq on, user scope
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = rig.downloads.path();
        BootServer real(test::TestLoop::loop(), c, o, {});
        UPDRAFT_COMPARE(real.start(), std::string("needs-system"));
        UPDRAFT_COMPARE(real.refusal(rig.two()), std::string("needs-system"));
        (void)s;
        NetbootConfig elsewhere = lab();
        elsewhere.address = "10.99.99.1";
        UPDRAFT_COMPARE(rig.make(elsewhere).start(), std::string("interface"));
        NetbootConfig pinned = lab();
        pinned.ipxeEfi = {"ipxe.efi", std::string(64, 'a')};
        pinned.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        UPDRAFT_COMPARE(rig.make(pinned).start(), std::string("file"));   // runDnsmasq off in the rig: the pin is still checked
    }

    // dnsmasq reads its hosts file and TFTP files after dropping root: they are world-readable, in a folder anyone can enter.
    void dnsmasqCanReadItsFilesAfterDroppingRoot()
    {
        Rig rig;
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;   // the rig never starts dnsmasq itself
        BootServer &s = rig.make(c);
        REQUIRE(s.start().empty());
        namespace fs = std::filesystem;
        const std::string dir = rig.state.filePath("netboot");
        const auto mode = [](const std::string &p) { return int(fs::status(base::Fs::path(p)).permissions() & fs::perms::mask); };
        UPDRAFT_COMPARE(mode(dir), 0755);
        UPDRAFT_COMPARE(mode(dir + "/tftp"), 0755);
        UPDRAFT_COMPARE(mode(dir + "/hosts"), 0644);
        UPDRAFT_COMPARE(mode(dir + "/dnsmasq.conf"), 0644);
        s.setPlan("cmd-13", base::Time::now() + std::chrono::hours(1), rig.two());
        UPDRAFT_COMPARE(*base::Fs::readFile(dir + "/hosts", 4096), std::string("52:54:00:00:00:01,web01\n52:54:00:00:00:02,web02\n"));
        UPDRAFT_COMPARE(mode(dir + "/hosts"), 0644);
    }

    // A plan the server cannot serve still ends: at once when it never will (user scope), with the problem at expiry
    // when it might still start (the interface may come up later).
    void aPlanItCannotServeStillGetsAResult()
    {
        Rig rig;
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        BootServer::Options o;
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = rig.downloads.path();
        std::optional<std::string> code;
        BootServer::Host h;
        h.result = [&](const std::string &, const std::string &, const std::string &c_, const std::string &) { code = c_; };
        c.workDir = rig.state.filePath("a");
        BootServer never(test::TestLoop::loop(), c, o, h);
        UPDRAFT_COMPARE(never.start(), std::string("needs-system"));
        never.resume(NetbootPlan::make("cmd-14", base::Time::now() + std::chrono::hours(1), rig.two()));
        UPDRAFT_COMPARE(code.value_or("none"), std::string("needs-system"));
        REQUIRE(!never.plan());
        NetbootConfig later = lab();
        later.address = "10.99.99.1";
        later.workDir = rig.state.filePath("b");
        code.reset();
        BootServer waiting(test::TestLoop::loop(), later, o, h);
        UPDRAFT_COMPARE(waiting.start(), std::string("interface"));
        waiting.resume(NetbootPlan::make("cmd-15", base::Time::now() + std::chrono::milliseconds(1500), rig.two()));
        REQUIRE(waiting.plan());   // kept while the server may still start
        REQUIRE(test::Wait::waitFor([&] { return code.has_value(); }, 6000));
        UPDRAFT_COMPARE(*code, std::string("interface"));
    }

    void theExecutorRefusesUnlessTheOwnerAllows()
    {
        struct Target : CommandTarget {
            void checkNow() override {}
            void setPaused(bool) override {}
            std::string deferralReason() const override { return {}; }
            std::vector<std::string> productNames() const override { return {}; }
            void acceptLicense(const std::string &, const std::string &) override {}
            bool install(const std::string &, const std::string &) override { return false; }
            bool rollback(const std::string &, const std::string &) override { return false; }
        } off;
        CommandExecutor ex(off);
        fleet::Command c;
        c.action = fleet::CommandAction::Netboot;
        const auto r = ex.run(c);
        UPDRAFT_COMPARE(r.outcome, std::string("refused"));
        UPDRAFT_COMPARE(r.code, std::string("netboot-off"));
    }
};

UPDRAFT_CASE(TstNetboot, readsTheOwnersSettings)
UPDRAFT_CASE(TstNetboot, writesDnsmasqAndIpxeFiles)
UPDRAFT_CASE(TstNetboot, bootScriptsInstallOnceThenBootLocally)
UPDRAFT_CASE(TstNetboot, servesAnInstallOnceAndReportsIt)
UPDRAFT_CASE(TstNetboot, aFileThatDoesNotMatchFailsTheCommand)
UPDRAFT_CASE(TstNetboot, anUnansweredInstallTimesOut)
UPDRAFT_CASE(TstNetboot, aNewCommandReplacesTheOldOneAndAnEmptyOneClears)
UPDRAFT_CASE(TstNetboot, aRestartPicksThePlanUpAgain)
UPDRAFT_CASE(TstNetboot, refusesWhatItCannotServe)
UPDRAFT_CASE(TstNetboot, dnsmasqCanReadItsFilesAfterDroppingRoot)
UPDRAFT_CASE(TstNetboot, aPlanItCannotServeStillGetsAResult)
UPDRAFT_CASE(TstNetboot, theExecutorRefusesUnlessTheOwnerAllows)
