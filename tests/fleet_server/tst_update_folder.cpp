// The fleet server's update folder over HTTP and gopher: what it hands out, what it never does, and that an old system's
// client installs from it.
#include "FleetServer.h"

#include "../legacy/LegacyFixture.h"
#include "../legacy/SocketStream.h"
#include "ServerConfig.h"
#include "Sockets.h"
#include "Utility.h"
#include "updraft/base/Text.h"
#include "updraft/base/Url.h"
#include "updraft/gopher_server/GopherServer.h"

#include <algorithm>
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
            options.adminToken = "ADMIN";
            options.updates.folder = u.root();
            options.updates.httpPort = options.updates.gopherPort = 0;
        }

        void start()
        {
            server = std::make_unique<FleetServer>(options);
            std::string why;
            REQUIRE_MESSAGE(server->start(&why), why);
        }

        Published u;
        FleetServer::Options options;
        std::unique_ptr<FleetServer> server;
    };

    static std::string ask(std::uint16_t port, const std::string& request)
    {
        TcpSocket s;
        s.connectToHost(std::string("127.0.0.1"), port);

        if (!s.waitForConnected(5000))
        {
            return "no connection";
        }

        s.write(request);
        std::string answer;

        while (s.waitForReadyRead(5000))
        {
            answer += s.readAll();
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
        Fleet f;
        f.start();

        const auto& u = f.server->updates();
        for (const std::string& url :
        {
            on("http", f.server->port(), "/updates"), on("http", u.httpPort(), "/updates"),
            on("gopher", u.gopherPort(), "/1/updates")
        })
        {
            FakeMachine m;
            m.onConnect = [](const std::string& server, int port, std::string* why) -> std::unique_ptr<legacy::Stream>
            {
                auto c = std::make_unique<Connection>();
                if (c->open(server, port))
                {
                    return c;
                }

                *why = "nobody answers";
                return nullptr;
            };

            Json settings = f.u.settings();
            settings.set("source", Json().set("url", url));
            legacy::Engine e(m, f.u.config(settings), f.u.state());
            std::string why;
            REQUIRE_MESSAGE(e.open(&why), why);
            REQUIRE_MESSAGE(e.check(&why), (url + ": " + why));
            REQUIRE_MESSAGE(e.install("fix", &why), (url + ": " + why));
            UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
            REQUIRE(Fs::removeTree(f.u.state()));
        }
    }

    void sendsFilesAsTheyAre()
    {
        Fleet f;
        std::string all;

        for (int i = 0; i < 300'000; ++i)
        {
            all += char(i * 7 + i / 256);
        }

        Published::put(f.u.releaseFolder("1.0.0") + "/every byte.bin", all);
        f.start();
        const auto& u = f.server->updates();
        REQUIRE(body(get(u.httpPort(), "/updates/releases/fix/v1.0.0/every%20byte.bin")) == all);
        REQUIRE(ask(u.gopherPort(), "/updates/releases/fix/v1.0.0/every byte.bin\r\n") == all);
        REQUIRE(ask(u.gopherPort(), "/updates/releases/fix/v1.0.0/every byte.bin\t+\r\n") ==
                all); // what gopher+ clients send
        const std::string head = get(u.httpPort(), "/updates/releases/fix/v1.0.0/every%20byte.bin", "HEAD");
        REQUIRE(Text::contains(head, "Content-Length: 300000\r\n"));
        REQUIRE(body(head).empty());
    }

    void handsOutUpdatesOnly()
    {
        Fleet f;
        const std::string root = f.u.root(), release = f.u.releaseFolder("1.0.0");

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
        f.start();
        const auto& u = f.server->updates();

        for (const std::string& path :
             { "/updates/channels.json", "/updates/channels.json.sig", "/updates/releases/fix/v1.0.0/manifest.json" })
        {
            REQUIRE_MESSAGE(starts(get(u.httpPort(), path), "HTTP/1.1 200"), path);
            REQUIRE_MESSAGE(starts(get(f.server->port(), path), "HTTP/1.1 200"), path);
            REQUIRE_MESSAGE(!starts(ask(u.gopherPort(), path + "\r\n"), "3"), path);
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
            REQUIRE_MESSAGE(!u.find(path), path);
            const std::string gopher = ask(u.gopherPort(), path + "\r\n"),
                              http = get(u.httpPort(), updraft::base::Url::percentEncode(path, true));
            REQUIRE_MESSAGE(starts(gopher, "3"), path);
            REQUIRE_MESSAGE(!Text::contains(gopher + http, "secret"), path);
            REQUIRE_MESSAGE(!starts(http, "HTTP/1.1 200"), path);
        }
    }

    // For the consoles: the trust file with its signature, only when they don't have this one yet, and only to who may see the fleet.
    void handsOutTheTrustFile()
    {
        Fleet f;
        f.start();
        const auto trust = [&](const std::string& seen, const std::string& token = "ADMIN")
        {
            return ask(f.server->port(),
                       "GET /admin/trust?seen=" + seen + " HTTP/1.0\r\nAuthorization: Bearer " + token + "\r\n\r\n");
        };

        REQUIRE(!Text::contains(trust("", "wrong"), "accounts"));
        const auto first = Json::parse(body(trust("")));
        REQUIRE(first);
        UPDRAFT_COMPARE((*first)["trust"]["file"].asString(), f.u.fleet.json());
        updraft::Trust mine(f.u.fleet.root.front().key(),
                            updraft::certs::Certificate::checkedBy(f.u.fleet.root.front()));
        std::string why;
        REQUIRE_MESSAGE(mine.take((*first)["trust"]["file"].asString(), (*first)["trust"]["signature"].asString(),
                                  &why) == updraft::Trust::Taken::Changed,
                        why);

        const std::string seen = updraft::Trust::seenAs(f.u.fleet.json(), f.u.fleet.sig(), {});
        REQUIRE((*Json::parse(body(trust(seen))))["trust"].isNull());
        f.u.trust(
            [](updraft::test::TestFleet& t)
            {
                t.file.twoPersonActions = { "run-script" };
            });
        UPDRAFT_COMPARE((*Json::parse(body(trust(seen))))["trust"]["file"].asString(),
                        f.u.fleet.json()); // without a restart
        std::filesystem::remove(Fs::path(f.u.root() + "/trust.json.sig"));
        REQUIRE((*Json::parse(body(trust(seen))))["trust"].isNull()); // half of it is nothing
    }

    // Whatever is asked for: only the files of the update come back.
    void anyRequestLeadsToAnUpdateOrNowhere()
    {
        Fleet f;
        Published::put(f.u.root() + "/publisher.key", "secret");
        Published::put(f.u.releaseFolder("1.0.0") + "/release.key", "secret");
        f.start();

        const std::string root = Fs::utf8(std::filesystem::canonical(Fs::path(f.u.root()))) + "/",
                          release = root + "releases/fix/v1.0.0/";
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

            const auto file = f.server->updates().find(place);

            if (!file)
            {
                continue;
            }

            ++found;
            REQUIRE_MESSAGE(std::any_of(allowed.begin(), allowed.end(),
                                        [&](const std::string& a)
                                        {
                                            return Text::lower(a) == Text::lower(*file);
                                        }),
                            place);
        }

        REQUIRE(found > 100);
    }

    // The ports for old systems have nothing else of the server on them, and nobody can change anything there.
    void thePortsOfTheirOwnHaveNothingElse()
    {
        Fleet f;
        f.start();
        const std::uint16_t port = f.server->updates().httpPort();

        for (const char* path : { "/health", "/admin/fleet", "/v1/report", "/metrics", "/" })
        {
            REQUIRE_MESSAGE(starts(get(port, path), "HTTP/1.1 404"), path);
        }

        for (const char* method : { "POST", "PUT", "DELETE" })
        {
            REQUIRE_MESSAGE(starts(get(port, "/updates/channels.json", method), "HTTP/1.1 405"), method);
            REQUIRE_MESSAGE(starts(get(f.server->port(), "/updates/channels.json", method), "HTTP/1.1 405"), method);
        }

        REQUIRE(starts(get(f.server->port(), "/admin/fleet"), "HTTP/1.1 401"));
    }

    void isOffUnlessAsked()
    {
        Fleet f;
        f.options.updates = {};
        f.start();
        REQUIRE(!f.server->updates().on());
        UPDRAFT_COMPARE(int(f.server->updates().httpPort()) + f.server->updates().gopherPort(), 0);
        REQUIRE(starts(get(f.server->port(), "/updates/channels.json"), "HTTP/1.1 404"));

        std::string why;
        f.options.updates.folder = "/no/such/folder";
        REQUIRE(!FleetServer(f.options).start(&why));
        REQUIRE(Text::contains(why, "/no/such/folder"));
        f.options.updates = { "", "", -1, 0 };
        REQUIRE(!FleetServer(f.options).start(&why));
        REQUIRE(Text::contains(why, "need updates"));
    }

    void readsItsSettings()
    {
        FleetServer::Options o;
        std::string why;
        REQUIRE_MESSAGE(ServerConfig::parse(
                            R"({"updates":"updates","updates_port":8080,"gopher_port":70,"updates_bind":"192.0.2.1"})",
                            "/srv/fleet", &o, &why),
                        why);
        UPDRAFT_COMPARE(o.updates.folder, std::string("/srv/fleet/updates"));
        UPDRAFT_COMPARE(o.updates.httpPort, 8080);
        UPDRAFT_COMPARE(o.updates.gopherPort, 70);
        UPDRAFT_COMPARE(o.updates.bind, std::string("192.0.2.1"));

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
        GopherServer::Options o;
        o.port = 0;
        o.maxPerAddress = 3;
        o.patience = std::chrono::milliseconds(300);
        int asked = 0;
        GopherServer server(o,
                            [&](const std::string&)
                            {
                                ++asked;
                                return std::nullopt;
                            });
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
        TcpSocket s;

        {
            GopherServer server({ "127.0.0.1", 0 },
                                [](const std::string&)
                                {
                                    return std::nullopt;
                                });
            std::string why;
            REQUIRE_MESSAGE(server.start(&why), why);
            s.connectToHost(std::string("127.0.0.1"), server.port());
            REQUIRE(s.waitForConnected(5000));
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }

        REQUIRE(s.waitForReadyRead(2000)); // that it is over
        REQUIRE(s.readAll().empty());
        UPDRAFT_COMPARE(s.state(), TcpSocket::UnconnectedState);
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
