// The fleet server's update folder over HTTP and gopher: what it hands out, what it never does, and that an old
// system's client installs from it.
#include "../../libs/fleet_server/src/FleetServer.h"
#include "../../libs/fleet_server/src/ServerConfig.h"
#include "../legacy/FakeMachine.h"
#include "../legacy/SocketStream.h"
#include "../legacy/UpdateFolder.h"
#include "support/Random.h"
#include "support/TcpSocket.h"
#include "support/TestAdmin.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/gopher_server/GopherServer.h"
#include "updraft/legacy/Engine.h"

#include <chrono>
#include <filesystem>
#include <memory>
#include <thread>

using updraft::base::Fs;
using updraft::base::Json;
using updraft::base::Text;
using updraft::gopher::GopherServer;
using updraft::test::FakeMachine;
using updraft::test::TcpSocket;
using Published = updraft::test::UpdateFolder; // the signed folder, not the class that hands it out
namespace legacy = updraft::legacy;

class TstUpdateFolder
{
    using Connection = updraft::test::SocketStream;

    struct Fleet
    {
        Fleet()
        {
            u.policy(1);
            u.release("1.0.0");
            options.http.port = 0;
            options.updates.folder = u.root();
            options.updates.httpPort = options.updates.gopherPort = 0;
        }

        void start()
        {
            server = std::make_unique<FleetServer>(options);

            std::string why;

            REQUIRE_MESSAGE(server->start(&why), why);
            updraft::test::TestAdmin::of(*server);
        }

        Published u;
        FleetServer::Options options;
        std::unique_ptr<FleetServer> server;
    };

    static std::string ask(std::uint16_t port, const std::string& request)
    {
        TcpSocket socket;

        socket.connectToHost(std::string("127.0.0.1"), port);

        if (!socket.waitForConnected(5000))
        {
            return "no connection";
        }

        socket.write(request);

        std::string answer;

        while (socket.waitForReadyRead(5000))
        {
            answer += socket.readAll();
        }

        return answer;
    }

    static std::string get(std::uint16_t port, const std::string& path, const std::string& method = "GET")
    {
        return ask(port, method + " " + path + " HTTP/1.0\r\n\r\n");
    }

    static bool starts(const std::string& s, std::string_view with) { return s.compare(0, with.size(), with) == 0; }

    static std::string body(const std::string& answer) { return answer.substr(answer.find("\r\n\r\n") + 4); }

    static std::string on(const char* scheme, std::uint16_t port, const char* folder)
    {
        return std::string(scheme) + "://127.0.0.1:" + std::to_string(port) + folder;
    }

public:
    void oldSystemsInstallFromIt()
    {
        Fleet fleet;

        fleet.start();

        const auto& updates = fleet.server->updates();
        for (const std::string& url :
             {
                 on("http", fleet.server->port(), "/updates"), on("http", updates.httpPort(), "/updates"),
                 on("gopher", updates.gopherPort(), "/1/updates")
             })
        {
            FakeMachine machine;

            machine.onConnect = [](const std::string& server, int port,
                                   std::string* why) -> std::unique_ptr<legacy::Stream>
            {
                auto connection = std::make_unique<Connection>();
                if (connection->open(server, port))
                {
                    return connection;
                }

                *why = "nobody answers";

                return nullptr;
            };

            Json settings = fleet.u.settings();

            settings.set("source", Json().set("url", url));

            const auto engine = legacy::Engine::make(machine, fleet.u.config(settings), fleet.u.state());
            std::string why;

            REQUIRE_MESSAGE(engine->open(&why), why);
            REQUIRE_MESSAGE(engine->check(&why), (url + ": " + why));
            REQUIRE_MESSAGE(engine->install("fix", &why), (url + ": " + why));
            UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
            REQUIRE(Fs::removeTree(fleet.u.state()));
        }
    }

    void sendsFilesAsTheyAre()
    {
        Fleet fleet;
        std::string all;

        for (int i = 0; i < 300'000; ++i)
        {
            all += char(i * 7 + i / 256);
        }

        Published::put(fleet.u.releaseFolder("1.0.0") + "/every byte.bin", all);
        fleet.start();

        const auto& updates = fleet.server->updates();

        REQUIRE(body(get(updates.httpPort(), "/updates/releases/fix/v1.0.0/every%20byte.bin")) == all);
        REQUIRE(ask(updates.gopherPort(), "/updates/releases/fix/v1.0.0/every byte.bin\r\n") == all);
        REQUIRE(ask(updates.gopherPort(), "/updates/releases/fix/v1.0.0/every byte.bin\t+\r\n") ==
                all); // what gopher+ clients send

        const std::string head = get(updates.httpPort(), "/updates/releases/fix/v1.0.0/every%20byte.bin", "HEAD");

        REQUIRE(Text::contains(head, "Content-Length: 300000\r\n"));
        REQUIRE(body(head).empty());
    }

    void handsOutUpdatesOnly()
    {
        Fleet fleet;
        const std::string root = fleet.u.root();
        const std::string release = fleet.u.releaseFolder("1.0.0");

        for (const char* name :
             { "/publisher.key", "/notes.txt", "/.hidden.json", "/releases/list.json", "/releases/fix/a.json" })
        {
            Published::put(root + name, "secret");
        }

        for (const char* name : { "/.env", "/release.key", "/server.PEM", "/setup.exe.tmp" })
        {
            Published::put(release + name, "secret");
        }

        const std::string outside = Fs::utf8(Fs::path(root).parent_path()) + "/outside.json";

        Published::put(outside, "secret");

        std::error_code ec;

        std::filesystem::create_symlink(Fs::path(outside), Fs::path(root + "/link.json"), ec);
        std::filesystem::create_directory(Fs::path(root + "/folder.json"), ec);
        fleet.start();

        const auto& updates = fleet.server->updates();

        for (const std::string& path :
             { "/updates/channels.json", "/updates/channels.json.sig", "/updates/releases/fix/v1.0.0/manifest.json" })
        {
            REQUIRE_MESSAGE(starts(get(updates.httpPort(), path), "HTTP/1.1 200"), path);
            REQUIRE_MESSAGE(starts(get(fleet.server->port(), path), "HTTP/1.1 200"), path);
            REQUIRE_MESSAGE(!starts(ask(updates.gopherPort(), path + "\r\n"), "3"), path);
        }

        const std::vector<std::string> refused =
        {
            "/updates",
            "/updates/",
            "/updates/publisher.key",
            "/updates/notes.txt",
            "/updates/.hidden.json",
            "/updates/releases",
            "/updates/releases/list.json",
            "/updates/releases/fix/a.json",
            "/updates/releases/fix/v1.0.0",
            "/updates/releases/fix/v1.0.0/",
            "/updates/releases/fix/v1.0.0/.env",
            "/updates/releases/fix/v1.0.0/release.key",
            "/updates/releases/fix/v1.0.0/server.PEM",
            "/updates/releases/fix/v1.0.0/setup.exe.tmp",
            "/updates/../outside.json",
            "/updates/releases/../channels.json",
            "/updates//channels.json",
            "/updates/./channels.json",
            "/updates/link.json",
            "/updates/folder.json",
            "/updates/missing.json",
            "/updates/channels.json.",
            "/updates/channels.json ",
            "/updates/a\\..\\channels.json",
            "/updates/C:/channels.json",
            "/channels.json",
            "channels.json",
            "",
            "/",
            "/updates/" + std::string(900, 'a') + ".json"
        };

        for (const std::string& path : refused)
        {
            REQUIRE_MESSAGE(!updates.find(path), path);

            const std::string gopher = ask(updates.gopherPort(), path + "\r\n");
            const std::string http = get(updates.httpPort(), updraft::base::Url::percentEncode(path, true));

            REQUIRE_MESSAGE(starts(gopher, "3"), path);
            REQUIRE_MESSAGE(!Text::contains(gopher + http, "secret"), path);
            REQUIRE_MESSAGE(!starts(http, "HTTP/1.1 200"), path);
        }
    }

    // For the consoles: the trust file with its signature, only when they don't have this one yet, and only to who may
    // see the fleet.
    void handsOutTheTrustFile()
    {
        Fleet fleet;

        fleet.start();

        const auto trust = [&](const std::string& seen, const std::string& token = ::updraft::test::TestAdmin::kToken)
        {
            return ask(fleet.server->port(),
                       "GET /admin/trust?seen=" + seen + " HTTP/1.0\r\nAuthorization: Bearer " + token + "\r\n\r\n");
        };

        REQUIRE(!Text::contains(trust("", "wrong"), "accounts"));

        const auto first = Json::parse(body(trust("")));

        REQUIRE(first);
        UPDRAFT_COMPARE((*first)["trust"]["file"].asString(), fleet.u.fleet.json());

        updraft::Trust mine(fleet.u.fleet.root.front().key(),
                            updraft::certs::Certificate::checkedBy(fleet.u.fleet.root.front()));
        std::string why;

        REQUIRE_MESSAGE(mine.take((*first)["trust"]["file"].asString(), (*first)["trust"]["signature"].asString(),
                                  &why) == updraft::Trust::Taken::Changed,
                        why);

        const std::string seen = updraft::Trust::seenAs(fleet.u.fleet.json(), fleet.u.fleet.sig(), {});

        REQUIRE((*Json::parse(body(trust(seen))))["trust"].isNull());

        const auto args = [](updraft::test::TestFleet& t)
        {
            t.file.twoPersonActions = { "run-script" };
        };

        fleet.u.trust(args);
        UPDRAFT_COMPARE((*Json::parse(body(trust(seen))))["trust"]["file"].asString(),
                        fleet.u.fleet.json()); // without a restart
        std::filesystem::remove(Fs::path(fleet.u.root() + "/trust.json.sig"));
        REQUIRE((*Json::parse(body(trust(seen))))["trust"].isNull()); // half of it is nothing
    }

    // Whatever is asked for: only the files of the update come back.
    void anyRequestLeadsToAnUpdateOrNowhere()
    {
        Fleet fleet;

        Published::put(fleet.u.root() + "/publisher.key", "secret");
        Published::put(fleet.u.releaseFolder("1.0.0") + "/release.key", "secret");
        fleet.start();

        const std::string root = Fs::utf8(std::filesystem::canonical(Fs::path(fleet.u.root()))) + "/";
        const std::string release = root + "releases/fix/v1.0.0/";
        const std::vector<std::string> allowed =
        {
            root + "channels.json", root + "channels.json.sig", release + "manifest.json",
            release + "manifest.json.sig", release + "FIX.BAT"
        };

        const std::vector<std::string> pieces =
        {
            "/updates/", "releases", "fix", "v1.0.0", "FIX.BAT", "channels.json", ".sig", "publisher", "release",
            ".key", "/", "..", ".", "\\", ":", "%2e", " ", std::string(1, '\0'), "\xc3"
        };

        updraft::test::Random rng(0x646f72);
        int found = 0;

        for (int i = 0; i < 20'000; ++i)
        {
            std::string place = i % 2 ? "/updates/releases/fix/v1.0.0/FIX.BAT" : "/updates/";

            for (int n = int(rng.bounded(5u)); n > 0; --n)
            {
                place.insert(rng.bounded(unsigned(place.size() + 1)), pieces[rng.bounded(unsigned(pieces.size()))]);
            }

            const auto file = fleet.server->updates().find(place);

            if (!file)
            {
                continue;
            }

            ++found;

            const auto matches = [&](const std::string& a)
            {
                return Text::lower(a) == Text::lower(*file);
            };

            REQUIRE_MESSAGE(std::ranges::any_of(allowed, matches), place);
        }

        REQUIRE(found > 100);
    }

    // The ports for old systems have nothing else of the server on them, and nobody can change anything there.
    void thePortsOfTheirOwnHaveNothingElse()
    {
        Fleet fleet;

        fleet.start();

        const std::uint16_t port = fleet.server->updates().httpPort();

        for (const char* path : { "/health", "/admin/fleet", "/v1/report", "/metrics", "/" })
        {
            REQUIRE_MESSAGE(starts(get(port, path), "HTTP/1.1 404"), path);
        }

        for (const char* method : { "POST", "PUT", "DELETE" })
        {
            REQUIRE_MESSAGE(starts(get(port, "/updates/channels.json", method), "HTTP/1.1 405"), method);
            REQUIRE_MESSAGE(starts(get(fleet.server->port(), "/updates/channels.json", method), "HTTP/1.1 405"),
                            method);
        }

        REQUIRE(starts(get(fleet.server->port(), "/admin/fleet"), "HTTP/1.1 401"));
    }

    void isOffUnlessAsked()
    {
        Fleet fleet;
        fleet.options.updates = {};

        fleet.start();
        REQUIRE(!fleet.server->updates().on());
        UPDRAFT_COMPARE(int(fleet.server->updates().httpPort()) + fleet.server->updates().gopherPort(), 0);
        REQUIRE(starts(get(fleet.server->port(), "/updates/channels.json"), "HTTP/1.1 404"));

        std::string why;

        fleet.options.updates.folder = "/no/such/folder";
        REQUIRE(!FleetServer(fleet.options).start(&why));
        REQUIRE(Text::contains(why, "/no/such/folder"));
        fleet.options.updates = { "", "", -1, 0 };
        REQUIRE(!FleetServer(fleet.options).start(&why));
        REQUIRE(Text::contains(why, "need updates"));
    }

    void readsItsSettings()
    {
        FleetServer::Options options;
        std::string why;

        REQUIRE_MESSAGE(ServerConfig::parse(
                            R"({"updates":"updates","updates_port":8080,"gopher_port":70,"updates_bind":"192.0.2.1"})",
                            "/srv/fleet", &options, &why),
                        why);
        UPDRAFT_COMPARE(options.updates.folder, std::string("/srv/fleet/updates"));
        UPDRAFT_COMPARE(options.updates.httpPort, 8080);
        UPDRAFT_COMPARE(options.updates.gopherPort, 70);
        UPDRAFT_COMPARE(options.updates.bind, std::string("192.0.2.1"));

        for (const char* bad :
        {
            R"({"updates":1})", R"({"updates_port":65536})", R"({"gopher_port":"70"})", R"({"gopher_port":-1})",
            R"({"updates_bind":true})"
        })
        {
            FleetServer::Options fresh;

            REQUIRE_MESSAGE(!ServerConfig::parse(bad, "/srv/fleet", &fresh, &why), bad);
        }
    }

    // Nobody keeps the gopher server busy: not with a line that never ends, one that never comes, or many connections.
    void gopherPutsUpWithLittle()
    {
        GopherServer::Options options;
        options.port = 0;
        options.maxPerAddress = 3;
        options.patience = std::chrono::milliseconds(300);
        int asked = 0;

        const auto find = [&](const std::string&)
        {
            ++asked;
            return std::nullopt;
        };

        GopherServer server(options, find);
        std::string why;

        REQUIRE_MESSAGE(server.start(&why), why);
        UPDRAFT_COMPARE(ask(server.port(), std::string(5000, 'a')), std::string());
        UPDRAFT_COMPARE(asked, 0);

        const auto began = std::chrono::steady_clock::now();

        UPDRAFT_COMPARE(ask(server.port(), "/upd"), std::string());
        REQUIRE(std::chrono::steady_clock::now() - began < std::chrono::seconds(4));

        std::vector<std::unique_ptr<TcpSocket>> idle;
        for (int i = 0; i < 3; ++i)
        {
            idle.push_back(std::make_unique<TcpSocket>());
            idle.back()->connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(idle.back()->waitForConnected(5000));
        }

        std::this_thread::sleep_for(std::chrono::milliseconds(50));
        REQUIRE(ask(server.port(), "/a\r\n").empty());
        std::this_thread::sleep_for(std::chrono::milliseconds(600)); // their time is over
        REQUIRE(starts(ask(server.port(), "/a\r\n"), "3"));
        UPDRAFT_COMPARE(asked, 1);

        GopherServer second({ "127.0.0.1", server.port() }, {});

        REQUIRE(!second.start(&why));
        REQUIRE(Text::contains(why, "cannot listen on"));
        REQUIRE(!GopherServer({ "localhost", 0 }, {}).start(&why));
    }

    void stopsWhileSomeoneIsConnected()
    {
        TcpSocket socket;

        {
            const auto find = [](const std::string&)
            {
                return std::nullopt;
            };

            GopherServer server({ "127.0.0.1", 0 }, find);
            std::string why;

            REQUIRE_MESSAGE(server.start(&why), why);
            socket.connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(socket.waitForConnected(5000));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        REQUIRE(socket.waitForReadyRead(2000)); // that it is over
        REQUIRE(socket.readAll().empty());
        UPDRAFT_COMPARE(socket.state(), TcpSocket::UnconnectedState);
    }
};

UPDRAFT_CASE(TstUpdateFolder, oldSystemsInstallFromIt)
UPDRAFT_CASE(TstUpdateFolder, sendsFilesAsTheyAre)
UPDRAFT_CASE(TstUpdateFolder, handsOutUpdatesOnly)
UPDRAFT_CASE(TstUpdateFolder, handsOutTheTrustFile)
UPDRAFT_CASE(TstUpdateFolder, anyRequestLeadsToAnUpdateOrNowhere)
UPDRAFT_CASE(TstUpdateFolder, thePortsOfTheirOwnHaveNothingElse)
UPDRAFT_CASE(TstUpdateFolder, isOffUnlessAsked)
UPDRAFT_CASE(TstUpdateFolder, readsItsSettings)
UPDRAFT_CASE(TstUpdateFolder, gopherPutsUpWithLittle)
UPDRAFT_CASE(TstUpdateFolder, stopsWhileSomeoneIsConnected)
