// Old systems find their fleet server: with nothing but a code, and again after it has got another address. The real
// client code against the real fleet server.
#include "../legacy/SocketStream.h"
#include "MovingServer.h"
#include "OldPc.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/discover_net/Network.h"
#include "updraft/legacy/BsdDatagrams.h"

#include <future>

using namespace updraft;
using base::Fs;
using base::Json;
using base::Text;
using test::OldPc;

class TstOldFinds
{
    // A real client that has nothing but a code, in an emulator that reaches this computer at UPDRAFT_HERE, its address
    // on the network. It looks for updates a few times; the server moves once the machine has joined.
    static void findsItTwice(MovingServer& bench, const std::string& folder, std::vector<std::string> command,
                             const std::string& state)
    {
        bench.oldBind = std::getenv("UPDRAFT_HERE");
        bench.findPort = discover::Question::kPort; // real clients ask nowhere else
        bench.s->stop();
        bench.open();

        const std::string code = bench.codeFor(bench.fleet.root.front().der(), true).text();

        REQUIRE((Fs::makeDirs(folder) &&
                 Fs::writeFileAtomic(folder + "/config.jsn", Json().set("enroll_code", code).dump())));

        const auto work = [&]
        {
            base::Process::Options options;
            options.timeoutMs = 500000;
            options.captureStderr = true;

            return base::Process::run("/usr/bin/env", command, options);
        };

        auto vm = std::async(std::launch::async, work);

        const auto runs = [&]
        {
            return vm.wait_for(std::chrono::milliseconds(200)) != std::future_status::ready;
        };

        const auto lastSeen = [&]
        {
            const auto id = bench.machines()[0]["machine"].asString();

            return bench.s->call("GET", "/admin/machines/" + id, bench.admin).body["last_seen"].asString();
        };

        while (bench.machines().size() == 0 && runs())
        {
        }

        const bool joined = bench.machines().size() == 1;
        std::string before;

        while (joined && (before = lastSeen()).empty() && runs())
        {
        }

        bench.move();

        const auto r = vm.get();

        if (const char* keep = std::getenv("UPDRAFT_RESULTS"))
        {
            std::filesystem::copy(folder + "/result", keep,
                                  std::filesystem::copy_options::recursive |
                                      std::filesystem::copy_options::overwrite_existing);
        }

        const auto file = [&](const std::string& name)
        {
            return Fs::readFile(folder + "/result/" + name, 1 << 20).value_or("(no " + name + ")");
        };

        REQUIRE_MESSAGE(joined, (r.output + r.errorOutput + file("CHECK.TXT")));
        CHECK_MESSAGE(lastSeen() > before, before);
        CHECK_MESSAGE(!Json::parse(file(state)).value_or(Json())["found"].asString().empty(), file(state));
        CHECK(!Text::contains(file("config.jsn") + file("CONFIG.JSN"), code));
    }

public:
    void aMovedServerIsFoundAndRemembered()
    {
        MovingServer bench;
        OldPc pc(bench, "pc", bench.code());

        bench.canAsk(pc);
        REQUIRE_MESSAGE(pc.run() == 0, pc.error);
        UPDRAFT_COMPARE(bench.shouts, 0);
        REQUIRE(pc.state()["member"]["key"].isString());
        bench.move();
        pc.run();
        REQUIRE(bench.shouts > 0);
        REQUIRE(!pc.state()["found"].asString().empty());

        // From then on it goes there at once, and its updates come from there, too.
        bench.shouts = 0;
        REQUIRE_MESSAGE(pc.run() == 0, pc.error);
        UPDRAFT_COMPARE(bench.shouts, 0);
        REQUIRE(Text::contains(pc.config(), "\"report\""));

        bench.move();
        pc.run();
        REQUIRE(bench.shouts > 0);
        REQUIRE_MESSAGE(pc.run() == 0, pc.error);
    }

    void theOwnerCanSwitchItOff()
    {
        MovingServer bench;
        OldPc pc(bench, "pc", bench.code());

        bench.canAsk(pc);
        REQUIRE_MESSAGE(pc.run() == 0, pc.error);

        auto config = *Json::parse(pc.config());
        Json report = config["report"];

        REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", config.set("report", report.set("find", false)).dump()));
        bench.move();
        pc.run();
        UPDRAFT_COMPARE(bench.shouts, 0);
        REQUIRE(pc.state()["found"].isNull());
    }

    void aCodeIsEnough()
    {
        MovingServer bench;

        for (const bool inFile : { true, false })
        {
            const auto code = bench.codeFor(bench.fleet.root.front().der(), true).text();
            OldPc pc(bench, inFile ? "one" : "two", {});

            bench.canAsk(pc);
            Fs::remove(pc.folder + "/config.jsn");

            if (inFile)
            {
                REQUIRE(Fs::writeFileAtomic(pc.folder + "/config.jsn", Json().set("enroll_code", code).dump()));
                pc.run();
            }
            else
            {
                pc.run({ "join-code", code });
            }

            REQUIRE_MESSAGE(pc.state()["member"]["key"].isString(), pc.error);
            REQUIRE(!Text::contains(pc.config(), code));
        }

        OldPc wrong(bench, "three", {});

        bench.canAsk(wrong);
        Fs::remove(wrong.folder + "/config.jsn");
        wrong.run({ "join-code", bench.codeFor("another root").text() });
        REQUIRE_MESSAGE(Text::contains(wrong.error, "another fleet"), wrong.error);
        REQUIRE(wrong.config().empty());
    }

    // Windows has a proxy for its own programs: what is on this network is none of its business.
    void noProxyIsAskedForAServerThatWasFound()
    {
        const auto networks = discover::Network::here();

        if (networks.empty())
        {
            return; // 127.0.0.1 never goes through a proxy, and there is no other address
        }

        MovingServer bench;
        const std::uint32_t here = networks.front().address;

        bench.oldBind = std::to_string(here >> 24) + "." + std::to_string(here >> 16 & 255) + "." +
                        std::to_string(here >> 8 & 255) + "." + std::to_string(here & 255);

        bench.s->stop();
        bench.open();

        OldPc pc(bench, "pc", {});
        int proxied = 0;
        const auto connect = pc.m.onConnect;

        bench.canAsk(pc);
        pc.m.systemProxies = legacy::ProxySettings::fromWindows("proxy.example.com:8080", "");

        pc.m.onConnect = [&](const std::string& server, int port, std::string* why)
        {
            proxied += server == "proxy.example.com" ? 1 : 0;
            return connect(server, port, why);
        };

        Fs::remove(pc.folder + "/config.jsn");
        pc.run({ "join-code", bench.codeFor(bench.fleet.root.front().der(), true).text() });
        REQUIRE_MESSAGE(pc.state()["member"]["key"].isString(), pc.error);
        pc.run(); // after a start
        REQUIRE_MESSAGE(pc.error.empty(), pc.error);
        UPDRAFT_COMPARE(proxied, 0);
    }

    // UPDRAFT_HERE=<address of this Mac> UPDRAFT_WINDOWS95=<disk image>, as in tst_old_members
    void aRealWindows95()
    {
        const char* image = std::getenv("UPDRAFT_WINDOWS95");

        if (!image)
        {
            return;
        }

        MovingServer bench;
        const std::string folder = bench.dir.path() + "/vm";
        const std::string root = UPDRAFT_SOURCE_DIR;

        // A proxy that is nowhere (RFC 5737): a request that went there would fail, and none leaves this network for
        // one that the disk has in its settings.
        std::string go = "C:\\WINDOWS\\REGEDIT.EXE /S PROXY.REG\r\n";

        REQUIRE(Fs::makeDirs(folder));
        std::filesystem::copy_file(root + "/build/win9x/updraft9x.exe", folder + "/UPDRAFT9X.EXE");

        for (int i = 0; i < 12; ++i)
        {
            go += "UPDRAFT9X.EXE check > CHECK.TXT\r\n";
        }

        const std::string proxy =
            "[HKEY_CURRENT_USER\\Software\\Microsoft\\Windows\\CurrentVersion\\Internet Settings]\r\n"
            "\"ProxyEnable\"=dword:00000001\r\n\"ProxyServer\"=\"192.0.2.1:8080\"\r\n";

        REQUIRE((Fs::writeFileAtomic(folder + "/PROXY.REG", "REGEDIT4\r\n\r\n" + proxy) &&
                 Fs::writeFileAtomic(folder + "/GO.BAT", go)));
        findsItTwice(bench, folder,
                     { "QEMU=1", "OPEN=1", root + "/tools/win9x/run-on-windows95.sh", image, folder, "300" },
                     "STATE.JSN");
    }

    // UPDRAFT_HERE, UPDRAFT_MACOS9_CD, UPDRAFT_MACOS9_DISK and HFS, as in tst_old_members
    void aRealMacOs9()
    {
        const char* cd = std::getenv("UPDRAFT_MACOS9_CD");
        const char* disk = std::getenv("UPDRAFT_MACOS9_DISK");

        if (!cd || !disk)
        {
            return;
        }

        MovingServer bench;
        const std::string folder = bench.dir.path() + "/vm";

        findsItTwice(
            bench, folder,
            { "OPEN=1", std::string(UPDRAFT_SOURCE_DIR) + "/tools/oldsystems/run-on-macos9.sh", cd, disk, folder, "8" },
            "state.jsn");
    }

    void aCodeIsEnoughForAServerWithoutACertificate()
    {
        MovingServer bench;

        bench.s->stop();
        bench.approveAs = "server-new";
        bench.keys = bench.dir.path() + "/new-key";
        bench.open();

        const std::string code = bench.code(true);
        OldPc pc(bench, "one", {});

        bench.canAsk(pc);
        Fs::remove(pc.folder + "/config.jsn");
        pc.run({ "join-code", code });
        REQUIRE_MESSAGE(pc.state()["member"]["key"].isString(), pc.error);

        // And it is found again, by the key that the code vouched for.
        bench.move();
        pc.run();
        REQUIRE(!pc.state()["found"].asString().empty());
        REQUIRE_MESSAGE(pc.run() == 0, pc.error);
        REQUIRE_MESSAGE(pc.view.trouble.empty(), pc.view.trouble);
    }
};

UPDRAFT_CASE(TstOldFinds, aMovedServerIsFoundAndRemembered)
UPDRAFT_CASE(TstOldFinds, theOwnerCanSwitchItOff)
UPDRAFT_CASE(TstOldFinds, aCodeIsEnough)
UPDRAFT_CASE(TstOldFinds, aCodeIsEnoughForAServerWithoutACertificate)
UPDRAFT_CASE(TstOldFinds, noProxyIsAskedForAServerThatWasFound)
UPDRAFT_CASE(TstOldFinds, aRealWindows95)
UPDRAFT_CASE(TstOldFinds, aRealMacOs9)
