// The fleet servers of this computer: what a server notes, and which notes the console believes.
#include "support/TempDir.h"
#include "support/Test.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Process.h"
#include "updraft/certs/HostName.h"
#include "updraft/fleet/LocalServers.h"
#include "updraft/tls_openssl/OpenSsl.h"

#include <filesystem>
#include <string>
#include <vector>

using namespace updraft;
using base::Fs;
using base::Json;
using fleet::LocalServers;

class TstLocalServers
{
    using Urls = std::vector<std::string>;

    struct World
    {
        test::TempDir dir;
        std::string mine = dir.filePath("mine");
        std::string others = dir.filePath("others");
        LocalServers servers
        {
            {
                mine,
                { others },
                false
            }
        };

        void put(const std::string& name, const std::string& text) const
        {
            REQUIRE(Fs::makeDirs(mine));
            REQUIRE(Fs::writeFileAtomic(mine + "/" + name, text));
        }

        static std::string text(const std::string& url, std::int64_t process, const std::string& since = "2026")
        {
            return Json().set("format", 1).set("url", url).set("process", process).set("since", since).dump();
        }
    };

public:
    void aServerIsFoundWhileItRuns()
    {
        World world;

        REQUIRE(world.servers.running().empty());
        UPDRAFT_COMPARE(world.servers.note("http://127.0.0.1:18600"), std::string());
        REQUIRE(world.servers.running() == Urls{ "http://127.0.0.1:18600" });

        const LocalServers console({ world.others, { world.mine }, false });

        REQUIRE(console.running() == Urls{ "http://127.0.0.1:18600" });
        world.servers.forget();
        REQUIRE(world.servers.running().empty());
    }

    void theNewestComesFirstAndOneThatDiedIsForgotten()
    {
        World world;
        const std::int64_t me = base::Process::currentPid();
        constexpr std::int64_t kNobody = 2147483000;

        world.put("old.json", World::text("http://127.0.0.1:1", me, "2026-01-01"));
        world.put("new.json", World::text("http://127.0.0.1:2", me, "2026-02-01"));
        world.put("dead.json", World::text("http://127.0.0.1:3", kNobody, "2026-03-01"));
        REQUIRE(world.servers.running() == Urls{ "http://127.0.0.1:2", "http://127.0.0.1:1" });
        UPDRAFT_COMPARE(world.servers.note("http://127.0.0.1:4"), std::string());
        REQUIRE(!Fs::existsAny(world.mine + "/dead.json"));
        REQUIRE(Fs::existsAny(world.mine + "/old.json"));
    }

    void whatIsNoNoteIsLeftOut()
    {
        World world;
        const std::int64_t me = base::Process::currentPid();

        world.put("a.json", "{");
        world.put("b.json", World::text("file:///etc/passwd", me));
        world.put("c.json", World::text("https://user:pw@fleet.example.com", me));
        world.put("d.json", World::text("not an address", me));
        world.put("e.json", World::text("http://127.0.0.1:1", 0));
        world.put("f.json", R"({"format":2,"url":"http://127.0.0.1:1","process":)" + std::to_string(me) + "}");
        world.put("g.txt", World::text("http://127.0.0.1:1", me));
        world.put("h.json", std::string(5000, ' ') + World::text("http://127.0.0.1:1", me));
        REQUIRE(world.servers.running().empty());
    }

#ifndef _WIN32
    void aNoteOthersCanWriteIsNotBelieved()
    {
        World world;

        namespace fs = std::filesystem;

        UPDRAFT_COMPARE(world.servers.note("http://127.0.0.1:18600"), std::string());
        fs::permissions(world.mine, fs::perms::all);
        REQUIRE(world.servers.running().empty());
        fs::permissions(world.mine, fs::perms::owner_all);
        REQUIRE(world.servers.running().size() == 1);

        const std::string file = world.mine + "/" + std::to_string(base::Process::currentPid()) + ".json";

        fs::permissions(file, fs::perms::owner_read | fs::perms::others_write);
        REQUIRE(world.servers.running().empty());
    }
#endif

    void theAddressIsOneThatWorksHere()
    {
        const std::string here = "http://127.0.0.1:8444";

        UPDRAFT_COMPARE(LocalServers::address("127.0.0.1", 8444, ""), here);
        UPDRAFT_COMPARE(LocalServers::address("0.0.0.0", 8444, ""), here);
        UPDRAFT_COMPARE(LocalServers::address("192.168.1.5", 8444, ""), std::string());
        UPDRAFT_COMPARE(LocalServers::address("0.0.0.0", 8444, "fleet.example.com"),
                        std::string("https://fleet.example.com:8444"));
    }

    void theNameComesFromTheCertificate()
    {
        test::TempDir dir;
        std::string why;
        const std::string cert = dir.filePath("c.pem");

        REQUIRE_MESSAGE(tls::OpenSsl::writeSelfSigned(cert, dir.filePath("k.pem"), &why), why);
        UPDRAFT_COMPARE(certs::HostName::of(Fs::readFile(cert, 100000).value()), std::string("localhost"));
        UPDRAFT_COMPARE(certs::HostName::of("no certificate"), std::string());
    }
};

UPDRAFT_CASE(TstLocalServers, theNameComesFromTheCertificate)
UPDRAFT_CASE(TstLocalServers, aServerIsFoundWhileItRuns)
UPDRAFT_CASE(TstLocalServers, theNewestComesFirstAndOneThatDiedIsForgotten)
UPDRAFT_CASE(TstLocalServers, whatIsNoNoteIsLeftOut)
#ifndef _WIN32
UPDRAFT_CASE(TstLocalServers, aNoteOthersCanWriteIsNotBelieved)
#endif
UPDRAFT_CASE(TstLocalServers, theAddressIsOneThatWorksHere)
