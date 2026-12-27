// The boot server role: its config checks, the files it writes (dnsmasq, iPXE, answer files), and the server itself
// on 127.0.0.1 without dnsmasq: one-shot installs, file checks, expiry, replacement and resuming after a restart.
#include "RootText.h"
#include "updraft/agent/AgentConfig.h"
#include "updraft/agent/BootDisk.h"
#include "updraft/agent/BootFiles.h"
#include "updraft/agent/BootServer.h"
#include "updraft/agent/CommandExecutor.h"
#include "updraft/boot_net/DnsmasqConfig.h"
#include "updraft/boot_net/Ipv4.h"
#include "updraft/base/Xml.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include "Files.h"
#include "Sockets.h"
#include "Test.h"
#include "TestLoop.h"
#include "Utility.h"

#include <algorithm>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <vector>

using namespace updraft;
using namespace updraft::agent;
using boot_net::Ipv4;
using fleet::BootProfile;

namespace
{

std::string sha(const std::string& s)
{
    return base::Crypto::sha256Hex(s);
}

// One raw GET; the whole answer (the server closes after it). The waits run the test loop, where the routes answer.
std::string get(std::uint16_t port, const std::string& path, const std::string& method = "GET",
                const std::string& content = {})
{
    test::TcpSocket s;
    s.connectToHost(std::string("127.0.0.1"), port);

    if (!s.waitForConnected(5000))
    {
        return {};
    }

    s.write(method + " " + path + " HTTP/1.1\r\nHost: x\r\n" +
            (content.empty() ? "" : "Content-Length: " + std::to_string(content.size()) + "\r\n") + "\r\n" + content);
    std::string answer;
    test::ElapsedTimer t;
    t.start();

    while (s.state() == test::TcpSocket::ConnectedState && t.elapsed() < 10000)
    {
        test::Wait::pump(std::chrono::milliseconds(10));

        if (s.waitForReadyRead(10))
        {
            answer += s.readAll();
        }
    }

    return answer + s.readAll();
}

int status(const std::string& a)
{
    return a.size() > 12 ? std::stoi(a.substr(9, 3)) : 0;
}

std::string body(const std::string& a)
{
    return a.substr(a.find("\r\n\r\n") + 4);
}

// The loopback interface's name: lo on Linux.
#ifdef __linux__
constexpr const char* kLoopback = "lo";
#else
constexpr const char* kLoopback = "lo0";
#endif

NetbootConfig lab()
{
    NetbootConfig c;
    c.enabled = true;
    c.dhcp = NetbootConfig::Dhcp::None;
    c.interfaceName = kLoopback;
    c.address = "127.0.0.1";
    c.serveAs = "10.0.2.2";
    c.httpPort = 0;
    return c;
}

// A boot server on 127.0.0.1 with a downloads folder holding a kernel and an initrd, and what it reported.
struct Rig
{
    test::TempDir downloads, state;
    const std::string kernel = "kernel bytes " + std::string(70000, 'k'),
                      initrd = "initrd bytes " + std::string(90000, 'i');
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

    BootServer& make(NetbootConfig c = lab())
    {
        c.workDir = state.filePath("netboot");
        BootServer::Options o;
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = downloads.path();
        o.runDnsmasq = false;
        BootServer::Host h;
        h.chunk = [this](const std::string&, const ScriptChunk& ch)
        {
            lines.push_back(ch.data);
            lastSeq = ch.seq;
        };

        h.result = [this](const std::string&, const std::string& o_, const std::string& c_, const std::string&)
        {
            outcome = o_;
            code = c_;
        };

        h.save = [this](const std::string& p)
        {
            saved = p;
        };

        server = std::make_unique<BootServer>(test::TestLoop::loop(), c, o, h);
        return *server;
    }

    BootProfile profile(const std::string& mac, const std::string& host) const
    {
        BootProfile b;
        b.mac = mac;
        b.hostname = host;
        b.kind = BootProfile::Kind::Debian;
        b.kernel = { "vmlinuz", sha(kernel) };
        b.initrd = { "initrd.gz", sha(initrd) };
        b.config =
            "d-i netcfg/get_hostname string {{hostname}}\nd-i preseed/late_command string wget -q -O- {{done_url}}\n";
        return b;
    }

    fleet::Netboot two() const
    {
        fleet::Netboot n;
        n.profiles = { profile("52:54:00:00:00:01", "web01"), profile("52:54:00:00:00:02", "web02") };
        return n;
    }

    bool verified()
    {
        return test::Wait::waitFor(
            [&]
            {
                return server->plan() && server->plan()->verified;
            },
            10000);
    }

    std::string output() const
    {
        std::string s;

        for (const auto& l : lines)
        {
            s += l;
        }

        return s;
    }

    std::string token(int i) const { return server->plan()->tokens[std::size_t(i)]; }
};

} // namespace

// The boot server role does not run on Windows (BootServer::checkHost): there a case that serves checks the refusal
// and stops.
#ifdef _WIN32
#define SERVES_HERE(rig)                                                                                                \
    do {                                                                                                               \
        UPDRAFT_COMPARE((rig).make().start(), std::string("unsupported"));                                             \
        UPDRAFT_SKIP("the boot server role does not run on Windows");                                                  \
    } while (0)
#else
#define SERVES_HERE(rig) \
    do {                 \
    } while (0)
#endif

class TstNetboot
{
public:
    // Every <CommandLine> in an answer file, decoded.
    static std::vector<std::string> commandLines(const std::string& xml)
    {
        base::XmlElement root;
        std::string why;
        REQUIRE_MESSAGE(base::Xml::read(xml, &root, &why), why);
        std::vector<std::string> out;
        collectCommandLines(root, &out);
        REQUIRE(!out.empty());
        return out;
    }

    static void collectCommandLines(const base::XmlElement& e, std::vector<std::string>* out)
    {
        if (e.name == "CommandLine")
        {
            out->push_back(e.text);
        }

        for (const auto& c : e.children)
        {
            collectCommandLines(c, out);
        }
    }

    void readsTheOwnersSettings()
    {
        const auto read = [](const std::string& json, std::string* why)
        {
            NetbootConfig c;
            const auto o = base::Json::parse(json);
            REQUIRE(o);
            return NetbootConfig::read(*o, "/var/lib/updraft", &c, why) ? std::optional(c) : std::nullopt;
        };

        std::string why;
        const std::string good =
            R"({"enabled":true,"interface":"bridge100","address":"10.20.0.1","dhcp_range":["10.20.0.100","10.20.0.199"],
                                     "ipxe":{"bios":{"name":"undionly.kpxe","sha256":")" +
            std::string(64, 'a') + R"("}}})";
        const auto c = read(good, &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->router, std::string("10.20.0.1")); // the host routes the lab network out
        UPDRAFT_COMPARE(c->dns, std::vector<std::string>{ "10.20.0.1" });
        UPDRAFT_COMPARE(c->serveAs, std::string("10.20.0.1"));
        UPDRAFT_COMPARE(c->workDir, std::string("/var/lib/updraft-netboot")); // beside the private state folder
        REQUIRE(read(R"({"enabled":false,"interface":""})", &why));           // off: nothing else is read

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"("interface":"bridge100; rm")",
                "netboot.interface"
            },
            {
                R"("address":"10.20.0.300")",
                "netboot.address"
            },
            {
                R"("netmask":"255.0.255.0")",
                "netboot.netmask"
            },
            {
                R"("dhcp_range":["10.20.1.100","10.20.1.199"])",
                "dhcp_range"
            },
            {
                R"("dhcp_range":["10.20.0.199","10.20.0.100"])",
                "dhcp_range"
            },
            {
                R"("dhcp_range":["10.20.0.1","10.20.0.199"])",
                "must not include"
            },
            {
                R"("router":"192.168.1.1")",
                "netboot.router"
            },
            {
                R"("dns":["one.one.one.one"])",
                "netboot.dns"
            },
            {
                R"("lease_minutes":1)",
                "lease_minutes"
            },
            {
                R"("dnsmasq":"dnsmasq")",
                "absolute"
            },
            {
                R"("dhcp":"isc")",
                "netboot.dhcp"
            },
            {
                R"("ipxe":{})",
                "netboot.ipxe"
            },
            {
                R"("ipxe":{"efi":{"name":"../ipxe.efi","sha256":")" + std::string(64, 'a') + R"("}})",
                "netboot.ipxe"
            },
        };

        for (const auto& [override_, expect] : bad)
        {
            auto o = *base::Json::parse(good);

            const auto patch = *base::Json::parse("{" + override_ + "}");
            for (const auto& [k, v] : patch.object())
            {
                o.set(k, v);
            }

            REQUIRE(!read(o.dump(), &why));
            REQUIRE_MESSAGE(why.find(expect) != std::string::npos, why);
        }

        // another DHCP server (the hypervisor's): no range and no iPXE pins needed
        REQUIRE_MESSAGE(read(R"({"enabled":true,"dhcp":"none","interface":")" + std::string(kLoopback) +
                                 R"(","address":"127.0.0.1","serve_as":"10.0.2.2"})",
                             &why),
                        why);
        UPDRAFT_COMPARE(Ipv4::text(*Ipv4::parse("10.20.0.255")), std::string("10.20.0.255"));

        for (const char* badIp : { "10.20.0", "10.20.0.1.2", "010.1.1.1", "1.1.1.256", "1..1.1", " 1.1.1.1" })
        {
            REQUIRE(!Ipv4::parse(badIp));
        }

        const std::string agent = R"({"scope":"system","root_certificate":")" UPDRAFT_TEST_ROOT
                                  R"(","source":{"kind":"https","url":"https://u.example.com"},"netboot":)";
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
        c.dns = { "10.20.0.1", "1.1.1.1" };
        c.ipxeBios = { "undionly.kpxe", std::string(64, 'a') };
        c.ipxeEfi = { "ipxe.efi", std::string(64, 'b') };
        const std::string conf = boot_net::DnsmasqConfig::text(c, { "/s/hosts", "/s/tftp", "/s/leases", "/s/pid" });

        for (const char* want :
             {
                 "port=0\n", "interface=bridge100\nbind-interfaces\n",
                 "dhcp-range=10.20.0.100,10.20.0.199,255.255.255.0,60m\n", "dhcp-option=option:router,10.20.0.1\n",
                 "dhcp-option=option:dns-server,10.20.0.1,1.1.1.1\n", "dhcp-hostsfile=/s/hosts\n",
                 "enable-tftp\ntftp-root=/s/tftp\n", "dhcp-match=set:efi64,option:client-arch,7\n",
                 "dhcp-match=set:efi64,option:client-arch,9\n", "dhcp-userclass=set:ipxe,iPXE\n",
                 "dhcp-boot=tag:!ipxe,tag:!efi64,tag:!arm64,undionly.kpxe\n", "dhcp-boot=tag:!ipxe,tag:efi64,ipxe.efi\n",
                 "dhcp-boot=tag:ipxe,http://10.20.0.1:8069/pxe.ipxe\n", "log-facility=-\n"
             })
        {
            REQUIRE_MESSAGE(conf.find(want) != std::string::npos, want);
        }

        // with dnsmasq installed, it reads the file as valid (it is never started here)
        const std::string dnsmasq = base::Fs::existsAny("/opt/homebrew/sbin/dnsmasq") ? "/opt/homebrew/sbin/dnsmasq"
                                    : base::Fs::existsAny("/usr/sbin/dnsmasq")        ? "/usr/sbin/dnsmasq"
                                                                                      : "";
        if (!dnsmasq.empty())
        {
            test::TempDir dir;
            base::Fs::writeFileAtomic(dir.filePath("dnsmasq.conf"), conf);
            const auto r = base::Process::run(dnsmasq, { "--test", "--conf-file=" + dir.filePath("dnsmasq.conf") });
            REQUIRE_MESSAGE(r.ok(), r.output);
        }

        UPDRAFT_COMPARE(boot_net::DnsmasqConfig::hosts({ { "52:54:00:aa:bb:cc", "web01" } }),
                        std::string("52:54:00:aa:bb:cc,web01\n"));
        REQUIRE(BootFiles::chainScript(c).find("chain http://10.20.0.1:8069/boot/${netX/mac:hexhyp}.ipxe") !=
                std::string::npos);
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("52-54-00-AA-BB-CC"), std::string("52:54:00:aa:bb:cc"));
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("52-54-00-aa-bb"), std::string());
        UPDRAFT_COMPARE(BootFiles::macFromHyphens("../../etc/passwd"), std::string());
        const auto lease = boot_net::DnsmasqConfig::leaseFromLog(
            "dnsmasq-dhcp[81]: 2743 DHCPACK(bridge100) 10.20.0.150 52:54:00:12:34:56 web01");
        REQUIRE(lease);
        UPDRAFT_COMPARE(lease->address, std::string("10.20.0.150"));
        UPDRAFT_COMPARE(lease->mac, std::string("52:54:00:12:34:56"));
        UPDRAFT_COMPARE(lease->hostname, std::string("web01"));
        REQUIRE(boot_net::DnsmasqConfig::leaseFromLog("dnsmasq-dhcp: DHCPACK(br0) 10.20.0.151 52:54:00:12:34:57"));
        REQUIRE(!boot_net::DnsmasqConfig::leaseFromLog("dnsmasq-dhcp: DHCPDISCOVER(br0) 52:54:00:12:34:57"));
        REQUIRE(!boot_net::DnsmasqConfig::leaseFromLog("dnsmasq-dhcp: DHCPACK(br0) 10.20.0.151 not-a-mac"));
    }

    // Only a verified, unexpired, unfinished profile installs; everything else boots locally. Each kind gets its args.
    void bootScriptsInstallOnceThenBootLocally()
    {
        NetbootConfig c = lab();
        c.httpPort = 8069;
        Rig rig;
        fleet::Netboot n = rig.two();
        n.profiles[1].kind = BootProfile::Kind::Ubuntu;
        n.profiles[1].iso = { "live.iso", std::string(64, 'c') };
        n.profiles[1].cmdline = "console=ttyS0";
        const auto now = base::Time::now();
        NetbootPlan plan = NetbootPlan::make("cmd-1", now + std::chrono::hours(1), n);
        const std::string local = BootFiles::localBootScript();
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now), local); // files not checked yet
        plan.verified = true;
        const std::string debian = BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now);
        REQUIRE(
            debian.find(
                "kernel http://10.0.2.2:8069/f/vmlinuz initrd=initrd.gz auto=true priority=critical url=http://10.0.2.2:8069/c/" +
                plan.tokens[0] + "/preseed.cfg hostname=web01") != std::string::npos);
        REQUIRE(debian.find("initrd http://10.0.2.2:8069/f/initrd.gz\nboot\n") != std::string::npos);
        const std::string ubuntu = BootFiles::bootScript(c, &plan, "52:54:00:00:00:02", now);
        REQUIRE(
            ubuntu.find(
                "url=http://10.0.2.2:8069/f/live.iso cloud-config-url=/dev/null autoinstall ds=nocloud-net;s=http://10.0.2.2:8069/c/" +
                plan.tokens[1] + "/ console=ttyS0") != std::string::npos);
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:99", now), local); // not listed
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now + std::chrono::hours(2)),
                        local); // expired
        plan.steps[0] = NetbootPlan::Step::Done;
        UPDRAFT_COMPARE(BootFiles::bootScript(c, &plan, "52:54:00:00:00:01", now), local);
        REQUIRE(local.find("iseq ${platform} efi && exit ||") != std::string::npos);
        REQUIRE(local.find("sanboot --no-describe --drive 0x80") != std::string::npos);
        BootProfile rhel = n.profiles[0];
        rhel.kind = BootProfile::Kind::Rhel;
        rhel.cmdline = "inst.repo=https://dl.rockylinux.org/pub/rocky/9/BaseOS/x86_64/os/";
        UPDRAFT_COMPARE(BootFiles::kernelArgs(c, rhel, "t"),
                        std::string("ip=dhcp inst.ks=http://10.0.2.2:8069/c/t/ks.cfg ") + rhel.cmdline);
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

        // every placeholder a person is offered is filled in ({{disk}} by WinPE)
        for (const auto kind : fleet::Netboot::kinds())
        {
            BootProfile b = n.profiles[0];
            b.kind = kind;
            b.config.clear();

            for (const auto& p : fleet::BootPlaceholders::of(kind))
            {
                b.config += p.name == "disk" ? std::string() : "[{{" + p.name + "}}]";
            }

            std::optional<std::string> filled;

            for (const char* name : { "preseed.cfg", "user-data", "ks.cfg", "autounattend.xml", "answer.toml" })
            {
                if (!filled)
                {
                    filled = BootFiles::answerFile(c, b, plan.tokens[0], name);
                }
            }

            REQUIRE(filled);
            REQUIRE_MESSAGE(filled->find("{{") == std::string::npos, *filled);
        }

        // the saved plan reads back; a damaged one is dropped
        plan.steps[1] = NetbootPlan::Step::Config;
        plan.seq = 7;
        const auto back = NetbootPlan::fromJson(plan.toJson());
        REQUIRE(back);
        UPDRAFT_COMPARE(back->tokens, plan.tokens);
        UPDRAFT_COMPARE(int(back->steps[1]), int(NetbootPlan::Step::Config));
        UPDRAFT_COMPARE(back->seq, std::int64_t(7));
        auto broken = plan.toJson();
        broken.set("tokens", base::Json::Array{ "short", "x" });
        REQUIRE(!NetbootPlan::fromJson(broken));
    }

    // The whole round: chain, boot script, kernel, config, done; the next boot is local and the command is applied.
    void servesAnInstallOnceAndReportsIt()
    {
        Rig rig;
        SERVES_HERE(rig);
        BootServer& s = rig.make();
        REQUIRE_MESSAGE(s.start().empty(), s.problemDetail());
        const auto port = s.port();
        UPDRAFT_COMPARE(status(get(port, "/f/vmlinuz")), 404); // nothing listed yet
        s.setPlan("cmd-7", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        REQUIRE(base::Text::contains(get(port, "/pxe.ipxe"),
                                     "/boot/${netX/mac:hexhyp}.ipxe ||\nexit 1\n")); // or UEFI stops at its boot menu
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
        REQUIRE(!rig.outcome); // web02 has not finished
        UPDRAFT_COMPARE(body(get(port, "/boot/52-54-00-00-00-01.ipxe")), BootFiles::localBootScript());
        UPDRAFT_COMPARE(body(get(port, "/boot/52-54-00-00-00-77.ipxe")), BootFiles::localBootScript());
        UPDRAFT_COMPARE(status(get(port, "/done/" + rig.token(1))), 200);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.outcome.has_value();
            },
            5000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("applied"));
        UPDRAFT_COMPARE(rig.saved, std::string()); // the plan is gone with its command
        UPDRAFT_COMPARE(status(get(port, "/f/vmlinuz")), 404);
        const std::string out = rig.output();

        for (const char* want :
        {
            "2 machine(s) to install: web01, web02", "files checked; 2 machine(s) install",
            "web01: network boot: installing", "web01: the installer fetched preseed.cfg",
            "web01: the installer reports it finished", "every machine finished"
        })
        {
            REQUIRE_MESSAGE(out.find(want) != std::string::npos, out);
        }

        REQUIRE(out.find("52:54:00") == std::string::npos); // no MACs unless the owner asks for them
    }

    void aFileThatDoesNotMatchFailsTheCommand()
    {
        Rig rig;
        SERVES_HERE(rig);
        BootServer& s = rig.make();
        REQUIRE(s.start().empty());
        fleet::Netboot n = rig.two();
        n.profiles[1].initrd.sha256 = std::string(64, 'f');
        s.setPlan("cmd-8", base::Time::now() + std::chrono::hours(1), n);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.outcome.has_value();
            },
            10000));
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
        SERVES_HERE(rig);
        BootServer& s = rig.make();
        REQUIRE(s.start().empty());
        s.setPlan("cmd-9", base::Time::now() + std::chrono::milliseconds(1500), rig.two());
        REQUIRE(rig.verified());
        REQUIRE(status(get(s.port(), "/done/" + rig.token(0))) == 200);
        const std::string tokenOfWeb02 = rig.token(1);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.outcome.has_value();
            },
            5000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("failed"));
        UPDRAFT_COMPARE(*rig.code, std::string("timeout"));
        REQUIRE(rig.output().find("web02: no word from its installer") != std::string::npos);
        UPDRAFT_COMPARE(status(get(s.port(), "/done/" + tokenOfWeb02)), 404); // too late
    }

    void aNewCommandReplacesTheOldOneAndAnEmptyOneClears()
    {
        Rig rig;
        SERVES_HERE(rig);
        BootServer& s = rig.make();
        REQUIRE(s.start().empty());
        s.setPlan("cmd-10", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        s.setPlan("cmd-11", base::Time::now() + std::chrono::hours(1), {});
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.outcome.has_value();
            },
            5000));
        UPDRAFT_COMPARE(*rig.code, std::string("")); // the empty one, applied: it cleared the set
        REQUIRE(rig.output().find("replaced by command cmd-11") != std::string::npos);
        REQUIRE(rig.output().find("boot profiles cleared") != std::string::npos);
        REQUIRE(!s.plan());
    }

    // After a restart the saved plan is served again, done machines stay done, and the output goes on numbering.
    void aRestartPicksThePlanUpAgain()
    {
        Rig rig;
        SERVES_HERE(rig);
        rig.make();
        REQUIRE(rig.server->start().empty());
        rig.server->setPlan("cmd-12", base::Time::now() + std::chrono::hours(1), rig.two());
        REQUIRE(rig.verified());
        REQUIRE(status(get(rig.server->port(), "/done/" + rig.token(0))) == 200);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.lastSeq >= 1;
            },
            5000));
        const std::string saved = rig.saved;
        const std::int64_t seqBefore = rig.lastSeq;
        rig.server.reset();
        rig.lines.clear();
        BootServer& again = rig.make();
        REQUIRE(again.start().empty());
        again.resume(*NetbootPlan::fromJson(*base::Json::parse(saved)));
        REQUIRE(rig.verified());
        UPDRAFT_COMPARE(body(get(again.port(), "/boot/52-54-00-00-00-01.ipxe")), BootFiles::localBootScript());
        REQUIRE(body(get(again.port(), "/boot/52-54-00-00-00-02.ipxe")).find("kernel ") != std::string::npos);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.lastSeq > seqBefore;
            },
            5000));
        REQUIRE(rig.output().find("resumed after a restart") != std::string::npos);
    }

    // The checks before serving: a DHCP server needs the system agent, and the address must be on the interface.
    void refusesWhatItCannotServe()
    {
        Rig rig;
        SERVES_HERE(rig);
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        BootServer& s = rig.make(c);
        BootServer::Options o; // runDnsmasq on, user scope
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
        pinned.ipxeEfi = { "ipxe.efi", std::string(64, 'a') };
        pinned.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        UPDRAFT_COMPARE(rig.make(pinned).start(),
                        std::string("file")); // runDnsmasq off in the rig: the pin is still checked
    }

    // dnsmasq reads its hosts file and TFTP files after dropping root: they are world-readable, in a folder anyone can enter.
    void dnsmasqCanReadItsFilesAfterDroppingRoot()
    {
        Rig rig;
        SERVES_HERE(rig);
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq; // the rig never starts dnsmasq itself
        BootServer& s = rig.make(c);
        REQUIRE(s.start().empty());
        namespace fs = std::filesystem;
        const std::string dir = rig.state.filePath("netboot");
        const auto mode = [](const std::string& p)
        {
            return int(fs::status(base::Fs::path(p)).permissions() & fs::perms::mask);
        };

        UPDRAFT_COMPARE(mode(dir), 0755);
        UPDRAFT_COMPARE(mode(dir + "/tftp"), 0755);
        UPDRAFT_COMPARE(mode(dir + "/hosts"), 0644);
        UPDRAFT_COMPARE(mode(dir + "/dnsmasq.conf"), 0644);
        s.setPlan("cmd-13", base::Time::now() + std::chrono::hours(1), rig.two());
        UPDRAFT_COMPARE(*base::Fs::readFile(dir + "/hosts", 4096),
                        std::string("52:54:00:00:00:01,web01\n52:54:00:00:00:02,web02\n"));
        UPDRAFT_COMPARE(mode(dir + "/hosts"), 0644);
    }

    // A plan the server cannot serve still ends: at once when it never will (user scope), with the problem at expiry
    // when it might still start (the interface may come up later).
    void aPlanItCannotServeStillGetsAResult()
    {
        Rig rig;
        SERVES_HERE(rig);
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        BootServer::Options o;
        o.scope = base::AppPaths::Scope::User;
        o.downloadsDir = rig.downloads.path();
        std::optional<std::string> code;
        BootServer::Host h;
        h.result = [&](const std::string&, const std::string&, const std::string& c_, const std::string&)
        {
            code = c_;
        };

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
        REQUIRE(waiting.plan()); // kept while the server may still start
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return code.has_value();
            },
            6000));
        UPDRAFT_COMPARE(*code, std::string("interface"));
    }

    // arm64 UEFI clients (client arch 11) get the arm64 iPXE, and plain BIOS clients never do.
    void arm64ClientsGetTheirOwnIpxe()
    {
        NetbootConfig c = lab();
        c.dhcp = NetbootConfig::Dhcp::Dnsmasq;
        c.rangeFirst = "10.0.2.100";
        c.rangeLast = "10.0.2.199";
        c.ipxeBios = { "undionly.kpxe", std::string(64, 'a') };
        c.ipxeArm64 = { "ipxe-arm64.efi", std::string(64, 'b') };
        const std::string conf = boot_net::DnsmasqConfig::text(c, { "/s/hosts", "/s/tftp", "/s/leases", "/s/pid" });
        REQUIRE(conf.find("dhcp-match=set:arm64,option:client-arch,11\n") != std::string::npos);
        REQUIRE(conf.find("dhcp-boot=tag:!ipxe,tag:arm64,ipxe-arm64.efi\n") != std::string::npos);
        REQUIRE(conf.find("dhcp-boot=tag:!ipxe,tag:!efi64,tag:!arm64,undionly.kpxe\n") != std::string::npos);
        REQUIRE(conf.find("tag:efi64,ipxe.efi") == std::string::npos); // not pinned
    }

    // A VM's install brings its guest tools and the Updraft agent: the agent and its config (which holds the fleet's
    // code to join with) are served under the profile's own token only.
    void guestToolsAndTheAgentComeWithTheInstall()
    {
        Rig rig;
        SERVES_HERE(rig);
        const std::string pkg = "!<arch>\n" + std::string(50000, 'd');
        base::Fs::writeFileAtomic(rig.downloads.filePath("updraft-agent.deb"), pkg);
        NetbootConfig c = lab();
        c.agentConfig = *base::Json::parse(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                                           R"(","report":{"url":"http://fleet:8457/v1/report"}})");
        BootServer& s = rig.make(c);
        REQUIRE(s.start().empty());
        fleet::Netboot n = rig.two();
        BootProfile& vm = n.profiles[0];
        vm.hypervisor = BootProfile::Hypervisor::Vmware;
        vm.guestTools = true;
        vm.agent = { "updraft-agent.deb", sha(pkg) };
        vm.config =
            "d-i pkgsel/include string curl {{guest_tools}}\nd-i preseed/late_command string in-target sh -c '{{agent_install}}'\n";
        n.profiles[1].config = "tools:[{{guest_tools}}] agent:[{{agent_install}}]";
        UPDRAFT_COMPARE(s.refusal(n), std::string());
        s.setPlan("cmd-20", base::Time::now() + std::chrono::hours(1), n);
        REQUIRE(rig.verified());
        const std::uint16_t port = s.port();
        const std::string t = rig.token(0), base = "/c/" + t + "/";
        const std::string preseed = body(get(port, base + "preseed.cfg"));
        REQUIRE(preseed.find("pkgsel/include string curl open-vm-tools\n") != std::string::npos);
        REQUIRE_MESSAGE(preseed.find("curl -fsS -o /tmp/updraft-agent.json http://10.0.2.2:0" + base + "agent.json") !=
                            std::string::npos,
                        preseed);
        REQUIRE(preseed.find("apt-get install -y -q /tmp/updraft-agent.deb") != std::string::npos);
        REQUIRE(preseed.find("rm -f /tmp/updraft-agent.json") != std::string::npos); // it holds the report token
        UPDRAFT_COMPARE(std::count(preseed.begin(), preseed.end(), '\''),
                        std::ptrdiff_t(2)); // the snippet adds no quotes
        const auto config = base::Json::parse(body(get(port, base + "agent.json")));
        REQUIRE(config);
        UPDRAFT_COMPARE((*config)["label"].asString(), std::string("web01"));
        UPDRAFT_COMPARE((*config)["report"]["url"].asString(), std::string("http://fleet:8457/v1/report"));
        UPDRAFT_COMPARE(body(get(port, base + "agent.deb")), pkg);
        UPDRAFT_COMPARE(status(get(port, base + "agent.rpm")), 404);
        UPDRAFT_COMPARE(status(get(port, "/c/" + std::string(32, '0') + "/agent.json")), 404);
        UPDRAFT_COMPARE(status(get(port, "/f/updraft-agent.deb")), 404); // only under its profile's token
        // web02 names no agent and no hypervisor: both placeholders stay harmless
        const std::string other = body(get(port, "/c/" + rig.token(1) + "/preseed.cfg"));
        UPDRAFT_COMPARE(other, std::string("tools:[] agent:[true]"));
        UPDRAFT_COMPARE(status(get(port, "/c/" + rig.token(1) + "/agent.json")), 404);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.output().find("installing the Updraft agent") != std::string::npos;
            },
            10000));
        REQUIRE(rig.output().find("web01: the installer fetched the agent's config") != std::string::npos);
        REQUIRE(rig.output().find("web01: installing the Updraft agent") != std::string::npos);
        // without the owner's agent_config a profile with an agent is refused
        Rig bare;
        BootServer& b = bare.make();
        REQUIRE(b.start().empty());
        fleet::Netboot withAgent = bare.two();
        withAgent.profiles[0].agent = { "updraft-agent.deb", sha(pkg) };
        base::Fs::writeFileAtomic(bare.downloads.filePath("updraft-agent.deb"), pkg);
        UPDRAFT_COMPARE(b.refusal(withAgent), std::string("agent-config"));
    }

    // Proxmox VE: its installer asks at one fixed address and is known by its MAC; the machine network-boots once, and is
    // done when its first start says so.
    void proxmoxInstallsOnce()
    {
        Rig rig;
        SERVES_HERE(rig);
        base::Fs::writeFileAtomic(rig.downloads.filePath("pve.iso"), "iso bytes");
        base::Fs::writeFileAtomic(rig.downloads.filePath("a.deb"), "deb bytes");
        NetbootConfig c = lab();
        c.agentConfig = *base::Json::parse(R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"("})");
        BootServer& s = rig.make(c);
        REQUIRE(s.start().empty());
        fleet::Netboot n = rig.two();
        BootProfile& p = n.profiles[0];
        p.kind = BootProfile::Kind::Proxmox;
        p.iso = { "pve.iso", sha("iso bytes") };
        p.agent = { "a.deb", sha("deb bytes") };
        p.config = "fqdn = \"{{hostname}}.lab\"\nurl = \"{{first_boot_url}}\"\n";
        s.setPlan("cmd-30", base::Time::now() + std::chrono::hours(1), n);
        const std::string mine =
            R"({"network_interfaces":[{"link":"a","mac":"52:54:00:00:00:99"},{"link":"b","mac":"52:54:00:00:00:01"}]})";
        REQUIRE(rig.verified());
        const std::uint16_t port = s.port();
        const std::string at = "http://10.0.2.2:0/c/" + rig.token(0);
        const std::string script = body(get(port, "/boot/52-54-00-00-00-01.ipxe"));
        REQUIRE_MESSAGE(
            base::Text::contains(
                script, "initrd=initrd.gz ramdisk_size=16777216 rw quiet splash=silent proxmox-start-auto-installer\n"),
            script);
        REQUIRE_MESSAGE(
            base::Text::contains(script, "/f/initrd.gz\ninitrd http://10.0.2.2:0/f/pve.iso proxmox.iso\nboot\n"),
            script);
        UPDRAFT_COMPARE(body(get(port, "/f/pve.iso")), std::string("iso bytes"));

        for (
            const std::string& bad :
            {
                std::string("{"), std::string("[]"),
                std::string(
                    R"({"network_interfaces":[{"mac":"52:54:00:00:00:02"},{"mac":7},3]})")
            }) // web02 is a Debian machine
        {
            UPDRAFT_COMPARE(status(get(port, "/proxmox", "POST", bad)), 404);
        }

        UPDRAFT_COMPARE(body(get(port, "/proxmox", "POST", mine)),
                        "fqdn = \"web01.lab\"\nurl = \"" + at + "/first-boot\"\n");
        const std::string first = body(get(port, "/c/" + rig.token(0) + "/first-boot"));
        REQUIRE(first.starts_with("#!/bin/sh\nset -e\n"));
        REQUIRE_MESSAGE(base::Text::contains(first, "updraftd proxmox-setup --bridge vmbr0 --storage \"$STORAGE\"\n"),
                        first);
        REQUIRE_MESSAGE(first.ends_with("curl -fsS -X POST http://10.0.2.2:0/done/" + rig.token(0) + "\n"), first);
        REQUIRE(base::Text::contains(body(get(port, "/boot/52-54-00-00-00-01.ipxe")),
                                     "nothing to install here")); // its next boot is from disk
        const std::string saved = rig.saved;
        rig.server.reset();
        rig.lines.clear();
        BootServer& again = rig.make(c);
        REQUIRE(again.start().empty());
        again.resume(*NetbootPlan::fromJson(*base::Json::parse(saved))); // and stays so when the boot server restarts
        REQUIRE(rig.verified());
        REQUIRE(
            base::Text::contains(body(get(again.port(), "/boot/52-54-00-00-00-01.ipxe")), "nothing to install here"));
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return base::Text::contains(rig.output(), "files checked; 1 machine(s) install at their next");
            },
            5000)); // web02
        UPDRAFT_COMPARE(status(get(again.port(), "/done/" + rig.token(0), "POST")), 200);
        UPDRAFT_COMPARE(status(get(again.port(), "/proxmox", "POST", mine)), 404);
        p.agent = {};
        UPDRAFT_COMPARE(
            BootFiles::proxmoxFirstBoot(c, p, "T"),
            std::string(
                "#!/bin/sh\nset -e\nexport DEBIAN_FRONTEND=noninteractive\ncurl -fsS -X POST http://10.0.2.2:0/done/T\n"));
    }

    // Beside a router's DHCP server: no address is handed out, and dnsmasq itself accepts the config.
    void proxyLeavesAddressesToTheRouter()
    {
        const std::string pin = R"({"name":"x","sha256":")" + std::string(64, 'a') + R"("})";
        const auto o = base::Json::parse(
            R"({"enabled":true,"dhcp":"proxy","interface":"en0","address":"192.168.1.77","ipxe":{"bios":)" + pin +
            R"(,"efi":)" + pin + "}}");
        REQUIRE(o);
        NetbootConfig c;
        std::string why;
        REQUIRE_MESSAGE(NetbootConfig::read(*o, "/var/lib/updraft", &c, &why), why);
        REQUIRE(c.runsDnsmasq());
        test::TempDir dir;
        const std::string conf = boot_net::DnsmasqConfig::text(
            c, { dir.filePath("hosts"), dir.path(), dir.filePath("leases"), dir.filePath("pid") });
        REQUIRE_MESSAGE(base::Text::contains(conf, "dhcp-range=192.168.1.0,proxy,255.255.255.0\n"), conf);
        REQUIRE(base::Text::contains(conf, "dhcp-leasefile=" + dir.filePath("leases") +
                                               "\n")); // else root opens the one dnsmasq was built with
        REQUIRE(base::Text::contains(conf, "pxe-service=tag:!ipxe,x86PC,Updraft,undionly.kpxe\n"));
        REQUIRE(base::Text::contains(conf, "pxe-service=tag:!ipxe,X86-64_EFI,Updraft,ipxe.efi\n"));
        REQUIRE(base::Text::contains(conf, "pxe-service=tag:ipxe,x86PC,Updraft,http://192.168.1.77:8069/pxe.ipxe\n"));
        REQUIRE(base::Text::contains(conf, "dhcp-boot=tag:ipxe,http://192.168.1.77:8069/pxe.ipxe\n"));

        for (const char* never : { "authoritative", "option:router", "option:dns-server", "ARM64" })
        {
            REQUIRE_MESSAGE(!base::Text::contains(conf, never), never);
        }

        for (const char* program : { "/opt/homebrew/sbin/dnsmasq", "/usr/sbin/dnsmasq" })
        {
            if (!base::Fs::existsAny(program))
            {
                continue;
            }

            REQUIRE(base::Fs::writeFileAtomic(dir.filePath("conf"), conf));
            const auto checked = base::Process::run(program, { "--test", "--conf-file=" + dir.filePath("conf") });
            REQUIRE_MESSAGE(checked.ok(), checked.errorOutput);
        }

        REQUIRE(!NetbootConfig::read(
            *base::Json::parse(R"({"enabled":true,"dhcp":"proxy","interface":"en0","address":"192.168.1.77"})"), "/s",
            &c, &why)); // no iPXE file
    }

    // dnsmasq that keeps stopping is given up, and tried again later; HTTP goes on all the while.
    void aDnsmasqGivenUpIsTriedAgain()
    {
#ifndef _WIN32
        test::TempDir dir;
        const std::string program = dir.filePath("dnsmasq"), good = dir.filePath("good");
        REQUIRE(base::Fs::writeFileAtomic(program, "#!/bin/sh\ncase \"$1\" in --test) exit 0;; esac\n[ -e '" + good +
                                                       "' ] && exec sleep 60\nsleep 1.5\nexit 3\n"));
        REQUIRE(test::File::setPermissions(program, test::Perm::permissionsFromMode(0755)));
        REQUIRE(base::Fs::writeFileAtomic(dir.filePath("ipxe.efi"), "loader"));
        NetbootConfig c;
        c.enabled = true;
        c.interfaceName = base::Fs::existsAny("/sys/class/net/lo") ? "lo" : "lo0";
        c.address = c.serveAs = "127.0.0.1";
        c.httpPort = 0;
        c.dnsmasq = program;
        c.workDir = dir.filePath("work");
        c.ipxeEfi = { "ipxe.efi", base::Crypto::sha256Hex("loader") };
        BootServer::Options o;
        o.downloadsDir = dir.path();
        o.dnsmasqPause = std::chrono::milliseconds(20);
        o.retry = std::chrono::milliseconds(200);
        BootServer server(test::TestLoop::loop(), c, o, {});
        UPDRAFT_COMPARE(server.start(), std::string());
        const auto port = server.port();
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return server.problem() == "dnsmasq";
            },
            10000));
        UPDRAFT_COMPARE(server.port(), port);
        REQUIRE(base::Fs::writeFileAtomic(good, ""));
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return server.problem().empty();
            },
            10000));
        UPDRAFT_COMPARE(server.port(), port);
#endif
    }

    void theOwnersWindowsSourceIsChecked()
    {
        const std::string pin = R"({"name":"wimboot.arm64","sha256":")" + std::string(64, 'a') + R"("})";
        const auto read = [&](const std::string& windows, std::string* why)
        {
            const auto o = base::Json::parse(
                R"({"enabled":true,"dhcp":"none","interface":"bridge102","address":"192.168.64.1","windows":)" +
                windows + "}");
            REQUIRE(o);
            NetbootConfig c;
            return NetbootConfig::read(*o, "/var/lib/updraft", &c, why) ? std::optional(c) : std::nullopt;
        };

        std::string why;
        const auto c = read(
            R"({"wimboot_arm64":)" + pin +
                R"(,"share":"\\\\192.168.64.1\\win","share_port":4450,"share_user":"lab","share_password":"s3cret-1"})",
            &why);
        REQUIRE_MESSAGE(c, why);
        UPDRAFT_COMPARE(c->windows.share, std::string("\\\\192.168.64.1\\win"));
        UPDRAFT_COMPARE(c->windows.sharePort, 4450);
        REQUIRE(c->windows.configured());

        const std::vector<std::pair<std::string, std::string>> bad =
        {
            {
                R"({"share":"\\\\h\\win","share_user":"lab","share_password":"p"})",
                "must pin wimboot"
            },
            {
                R"({"wimboot_arm64":)" + pin + R"(,"share":"//h/win","share_user":"lab","share_password":"p"})",
                "share must be"
            },
            {
                R"({"wimboot_arm64":)" + pin +
                    R"(,"share":"\\\\h\\win\\deeper","share_user":"lab","share_password":"p"})",
                "share must be"
            },
            {
                R"({"wimboot_arm64":)" + pin + R"(,"share":"\\\\h\\win","share_user":"lab","share_password":"a&b"})",
                "share_password"
            },
            {
                R"({"wimboot_arm64":)" + pin + R"(,"share":"\\\\h\\win","share_user":"lab","share_password":"100%"})",
                "share_password"
            },
            {
                R"({"wimboot_arm64":)" + pin + R"(,"share":"\\\\h\\win","share_user":"lab"})",
                "share_password"
            },
            {
                R"({"wimboot_arm64":)" + pin +
                    R"(,"share":"\\\\h\\win","share_user":"lab","share_password":"p","share_port":70000})",
                "share_port"
            },
        };

        for (const auto& [json, reason] : bad)
        {
            REQUIRE_MESSAGE(!read(json, &why), json);
            REQUIRE_MESSAGE(base::Text::contains(why, reason), why);
        }
    }

    // An .msi agent is installed by msiexec with the owner's config as CONFIG; its own steps lock the state folder down.
    void windowsMsiAgentInstallsThroughMsiexec()
    {
        NetbootConfig c = lab();
        c.agentConfig = *base::Json::parse(R"({"root_certificate":")" UPDRAFT_TEST_ROOT R"("})");
        BootProfile p;
        p.kind = BootProfile::Kind::Windows;
        p.agent = fleet::FileRef{ "UpdraftAgent-0.1.0-windows-arm64.msi", std::string(64, 'a') };
        const std::string line = BootFiles::agentInstall(c, p, "TOK");
        REQUIRE_MESSAGE(base::Text::contains(line, "/c/TOK/agent.msi && msiexec /i "), line);
        REQUIRE_MESSAGE(base::Text::contains(line, " /qn "), line);
        REQUIRE_MESSAGE(base::Text::contains(line, "CONFIG=\"%TEMP%\\updraft-agent.json\""), line);
        REQUIRE_MESSAGE(!base::Text::contains(line, "install-service"), line);
    }

    // wimboot, WinPE's files and the drivers in one script; updraft.cmd maps the owner's share and runs Setup with the
    // answer file; after WinPE has its files the machine boots its disk, and done comes from the installed system.
    void windowsBootsWinPeOnceAndRunsSetup()
    {
        Rig rig;
        SERVES_HERE(rig);

        std::map<std::string, std::string> files =
        {
            {
                "wimboot.arm64",
                "wimboot"
            },
            {
                "w-bcd",
                "bcd"
            },
            {
                "w-boot.sdi",
                "sdi"
            },
            {
                "w-boot.wim",
                std::string(80000, 'w')
            },
            {
                "netkvm.inf",
                "inf"
            },
            {
                "netkvm.sys",
                "sys"
            },
            {
                "tools.zip",
                "PK"
            },
            {
                "updraft-agent.zip",
                "PKagent"
            }
        };

        for (const auto& [name, bytes] : files)
        {
            base::Fs::writeFileAtomic(rig.downloads.filePath(name), bytes);
        }

        const auto ref = [&](const std::string& name)
        {
            return fleet::FileRef{ name, sha(files[name]) };
        };

        NetbootConfig c = lab();
        c.agentConfig =
            *base::Json::parse(R"({"root_certificate":")" UPDRAFT_TEST_ROOT
                               R"(","state_dir":"/var/lib/updraft","report":{"url":"https://fleet/v1/report"}})");
        BootProfile p;
        p.mac = "52:54:00:00:00:09";
        p.hostname = "win01";
        p.kind = BootProfile::Kind::Windows;
        p.arch = BootProfile::Arch::Arm64;
        p.hypervisor = BootProfile::Hypervisor::Qemu;
        p.guestTools = true;
        p.bcd = ref("w-bcd");
        p.bootSdi = ref("w-boot.sdi");
        p.bootWim = ref("w-boot.wim");
        p.drivers = { ref("netkvm.inf"), ref("netkvm.sys") };
        p.tools = ref("tools.zip");
        p.agent = ref("updraft-agent.zip");
        p.config =
            "<unattend><!-- x --><DiskID>{{disk}}</DiskID><CommandLine>{{guest_tools}}</CommandLine>"
            "<CommandLine>{{agent_install}}</CommandLine><CommandLine>curl.exe -X POST {{done_url}}</CommandLine></unattend>";
        fleet::Netboot n;
        n.profiles = { p };

        { // without the owner's Windows source nothing is served
            BootServer& bare = rig.make(c);
            REQUIRE(bare.start().empty());
            UPDRAFT_COMPARE(bare.refusal(n), std::string("windows-source"));
        }

        c.windows.wimbootArm64 = ref("wimboot.arm64");
        c.windows.share = "\\\\10.0.2.1\\win";
        c.windows.sharePort = 4450;
        c.windows.shareUser = "lab";
        c.windows.sharePassword = "pw-1";
        BootServer& s = rig.make(c);
        REQUIRE(s.start().empty());
        UPDRAFT_COMPARE(s.refusal(n), std::string());
        s.setPlan("cmd-30", base::Time::now() + std::chrono::hours(1), n);
        REQUIRE(rig.verified());
        const std::uint16_t port = s.port();
        const std::string t = rig.token(0), at = "http://10.0.2.2:0";
        const std::string script = body(get(port, "/boot/52-54-00-00-00-09.ipxe"));
        REQUIRE_MESSAGE(base::Text::contains(script, "kernel " + at + "/f/wimboot.arm64\n"), script);
        REQUIRE(base::Text::contains(script, "initrd -n BCD " + at + "/f/w-bcd\n"));
        REQUIRE(base::Text::contains(script, "initrd -n boot.wim " + at + "/f/w-boot.wim\n"));
        REQUIRE(base::Text::contains(script, "initrd -n updraft.cmd " + at + "/c/" + t + "/updraft.cmd\n"));
        REQUIRE(base::Text::contains(script, "initrd -n netkvm.sys " + at + "/f/netkvm.sys\nboot\n"));
        UPDRAFT_COMPARE(body(get(port, "/boot/52-54-00-00-00-09.ipxe")),
                        script); // booting again before WinPE has its files
        UPDRAFT_COMPARE(body(get(port, "/f/w-boot.wim")), files["w-boot.wim"]);
        UPDRAFT_COMPARE(body(get(port, "/f/wimboot.arm64")), files["wimboot.arm64"]);
        UPDRAFT_COMPARE(status(get(port, "/f/updraft-agent.zip")), 404); // only under the profile's token
        const std::string cmd = body(get(port, "/c/" + t + "/updraft.cmd"));
        REQUIRE(base::Text::contains(cmd, "\r\n"));
        REQUIRE(!base::Text::contains(base::Text::replaceAll(cmd, "\r\n", ""), "\n"));
        REQUIRE(base::Text::contains(cmd, "drvload X:\\updraft\\drivers\\netkvm.inf\r\n"));
        REQUIRE(!base::Text::contains(cmd, "drvload X:\\updraft\\drivers\\netkvm.sys"));
        REQUIRE(base::Text::contains(cmd, "net use S: \\\\10.0.2.1\\win /user:lab pw-1 /TCPPORT:4450 /persistent:no"));
        REQUIRE(base::Text::contains(cmd, "ping -n 1 -w 1000 10.0.2.1 "));
        REQUIRE(base::Text::contains(cmd, "BypassTPMCheck")); // a lab VM
        REQUIRE(base::Text::contains(cmd, "S:\\sources\\setup.exe /unattend:X:\\updraft\\unattend.xml"));
        REQUIRE(!base::Text::contains(cmd, "findstr")); // not in WinPE
        REQUIRE(base::Text::contains(body(get(port, "/c/" + t + "/winpeshl.ini")), "System32\\updraft.cmd"));
        const std::string xml = body(get(port, "/c/" + t + "/autounattend.xml"));
        REQUIRE_MESSAGE(base::Text::contains(xml, "<DiskID>{{disk}}</DiskID>"), xml); // WinPE fills it in
        REQUIRE(base::Text::contains(xml, "<!-- x -->"));
        REQUIRE(base::Text::contains(xml,
                                     "pnputil /add-driver &quot;%TEMP%\\updraft-tools\\*.inf&quot; /subdirs /install"));
        REQUIRE(base::Text::contains(xml, at + "/f/tools.zip &amp;&amp; "));
        REQUIRE(base::Text::contains(xml, at + "/c/" + t + "/agent.zip &amp;&amp; tar -xf"));
        REQUIRE(
            base::Text::contains(xml, "updraftd.exe&quot; prepare-state --state-dir")); // the folder locked down first
        REQUIRE(base::Text::contains(xml, "updraftd.exe&quot; install-service --config"));
        REQUIRE(base::Text::contains(xml, "updraft.exe&quot; start &quot;&quot;")); // the tray app, when the zip has it

        for (const std::string& line : TstNetboot::commandLines(xml)) // Windows rejects the whole file past 1024
        {
            REQUIRE_MESSAGE(line.size() <= 1024, line.size());
        }

        REQUIRE(!base::Text::contains(xml, "&&"));
        REQUIRE(base::Text::contains(xml, "curl.exe -X POST " + at + "/done/" + t + "<"));
        UPDRAFT_COMPARE(body(get(port, "/c/" + t + "/agent.zip")), files["updraft-agent.zip"]);
        const auto config = base::Json::parse(body(get(port, "/c/" + t + "/agent.json")));
        REQUIRE(config);
        UPDRAFT_COMPARE((*config)["label"].asString(), std::string("win01"));
        REQUIRE((*config)["state_dir"].isNull()); // Windows keeps its own state folder
        UPDRAFT_COMPARE(status(get(port, "/c/" + t + "/agent.deb")), 404);
        // Setup reboots several times before done: from now on the machine boots its disk
        REQUIRE(base::Text::contains(body(get(port, "/boot/52-54-00-00-00-09.ipxe")), "booting the local disk"));
        UPDRAFT_COMPARE(status(get(port, "/done/" + t, "POST")), 200);
        REQUIRE(test::Wait::waitFor(
            [&]
            {
                return rig.outcome.has_value();
            },
            10000));
        UPDRAFT_COMPARE(*rig.outcome, std::string("applied"));
        // no hypervisor: Windows 11's hardware checks are left as they are, and no tools without a .zip
        p.hypervisor = BootProfile::Hypervisor::None;
        p.tools = {};
        REQUIRE(!base::Text::contains(BootFiles::winpeScript(c, p), "LabConfig"));
        UPDRAFT_COMPARE(BootFiles::windowsGuestTools(c, p), std::string("rem no guest tools"));
        p.hypervisor = BootProfile::Hypervisor::Vmware;
        p.tools = ref("tools.zip");
        REQUIRE(base::Text::contains(BootFiles::windowsGuestTools(c, p), "setup.exe\" /S /v\"/qn REBOOT=R\""));
        c.windows.sharePort = 0;
        REQUIRE(!base::Text::contains(BootFiles::winpeScript(c, p), "TCPPORT"));
    }

    // The boot disk: a raw FAT volume holding iPXE as the removable-media loader and a script that chains to the
    // boot server until it answers.
    void aBootDiskChainsToTheBootServer()
    {
        const std::string script = BootDisk::script("http://192.168.64.1:8069/boot.ipxe");
        REQUIRE(script.starts_with("#!ipxe\n"));
        REQUIRE(script.find("chain http://192.168.64.1:8069/boot.ipxe && exit ||\n") != std::string::npos);
        REQUIRE(script.find("goto retry") != std::string::npos);
        UPDRAFT_COMPARE(BootDisk::loaderName(BootProfile::Arch::Arm64), std::string("BOOTAA64.EFI"));
#ifdef __APPLE__
        test::TempDir dir;
        base::Fs::writeFileAtomic(dir.filePath("ipxe.efi"), "MZ" + std::string(200000, 'x'));
        const std::string disk = dir.filePath("boot.img");
        UPDRAFT_COMPARE(BootDisk::write(disk, BootProfile::Arch::Arm64, dir.filePath("ipxe.efi"), "http://h/boot.ipxe"),
                        std::string());
        const auto bytes = base::Fs::readFile(disk, 64 * 1024 * 1024);
        REQUIRE(bytes);
        REQUIRE(bytes->size() > 200000);
        REQUIRE(bytes->substr(510, 2) == "\x55\xaa"); // a boot sector, no partition map
        REQUIRE(bytes->find("FAT") != std::string::npos);
        REQUIRE(bytes->find("BOOTAA64EFI") != std::string::npos); // its directory entry (8.3 name)
        REQUIRE(bytes->find("chain http://h/boot.ipxe") != std::string::npos);
        REQUIRE(!BootDisk::write(disk, BootProfile::Arch::Arm64, dir.filePath("missing.efi"), "http://h/").empty());
#endif
    }

    void theExecutorRefusesUnlessTheOwnerAllows()
    {
        struct Target : CommandTarget
        {
            void checkNow() override {}

            void setPaused(bool) override {}

            std::string deferralReason() const override { return {}; }

            std::vector<std::string> productNames() const override { return {}; }

            void acceptLicense(const std::string&, const std::string&) override {}

            bool install(const std::string&, const std::string&) override { return false; }

            bool rollback(const std::string&, const std::string&) override { return false; }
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
UPDRAFT_CASE(TstNetboot, arm64ClientsGetTheirOwnIpxe)
UPDRAFT_CASE(TstNetboot, guestToolsAndTheAgentComeWithTheInstall)
UPDRAFT_CASE(TstNetboot, aBootDiskChainsToTheBootServer)
UPDRAFT_CASE(TstNetboot, proxmoxInstallsOnce)
UPDRAFT_CASE(TstNetboot, proxyLeavesAddressesToTheRouter)
UPDRAFT_CASE(TstNetboot, aDnsmasqGivenUpIsTriedAgain)
UPDRAFT_CASE(TstNetboot, theOwnersWindowsSourceIsChecked)
UPDRAFT_CASE(TstNetboot, windowsMsiAgentInstallsThroughMsiexec)
UPDRAFT_CASE(TstNetboot, windowsBootsWinPeOnceAndRunsSetup)
