// Updates over HTTP and gopher: the same rules as for a folder, whatever the server says or leaves out.
#include "FakeMachine.h"
#include "FakeServer.h"
#include "UpdateFolder.h"
#include "updraft/legacy/CentralSettings.h"
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Engine.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Release.h"

#include <algorithm>
#include <cstring>

using namespace updraft;
using base::Json;
using legacy::Address;
using legacy::Download;
using legacy::Paths;
using test::FakeMachine;
using test::UpdateFolder;

class TstLegacyNetwork
{
    static bool contains(const std::string& s, std::string_view part) { return s.find(part) != std::string::npos; }

    static constexpr const char* kBoth[] = { "http://server/updates", "gopher://server/1/updates" };

    struct Setup
    {
        explicit Setup(const std::string& url)
            : server(u.root())
        {
            u.policy(1);
            u.release("1.0.0");
            server.serve(m);
            settings = u.settings();
            settings.set("source", Json().set("url", url));
        }

        // "" when it was installed, else why not
        std::string install()
        {
            const auto engine = legacy::Engine::make(m, u.config(settings), u.state());
            std::string why;

            REQUIRE_MESSAGE(engine->open(&why), why);

            if (!engine->check(&why))
            {
                return why;
            }

            return engine->install("fix", &why) ? std::string() : why;
        }

        UpdateFolder u;
        FakeMachine m;
        FakeServer server;
        Json settings;
    };

    static std::string address(const char* url)
    {
        std::string why;
        const auto parsedAddress = Address::parse(url, Paths(Paths::Style::Windows), &why);

        return parsedAddress
                   ? parsedAddress->server() + "|" + std::to_string(parsedAddress->port()) + "|" + parsedAddress->path()
                   : why;
    }

public:
    void readsAddresses()
    {
        UPDRAFT_COMPARE(address("http://Server/updates/"), std::string("server|80|/updates"));
        UPDRAFT_COMPARE(address("http://10.0.2.2:8445/a%20b"), std::string("10.0.2.2|8445|/a%20b"));
        UPDRAFT_COMPARE(address("http://server"), std::string("server|80|"));
        UPDRAFT_COMPARE(address("gopher://server/1/updates"), std::string("server|70|/updates"));
        UPDRAFT_COMPARE(address("gopher://server:7070/1/my%20files/"), std::string("server|7070|/my files"));

        for (const char* root : { "gopher://server", "gopher://server/", "gopher://server/1", "gopher://server/1/" })
        {
            UPDRAFT_COMPARE(address(root), std::string("server|70|"));
        }

        UPDRAFT_COMPARE(address("file:///D:/updates"), std::string("|0|D:\\updates"));

        for (const char* bad :
             {
                 "gopher://server/updates", "http://user:pw@server/updates", "http://server/updates?a=1",
                 "http://server/updates#a", "http://[::1]/updates", "http://server:0/updates", "http:///updates",
                 "http://server/a/../b", "https://server/updates", "ftp://server/updates", "server/updates", "",
                 "gopher://server/1/a%0d%0ab", "http://-x/updates"
             })
        {
            REQUIRE_MESSAGE(contains(address(bad), "source.url"), bad);
        }
    }

    void readsNumbers()
    {
        REQUIRE(Address::ipv4("10.0.2.2") == std::uint32_t(0x0a000202));
        REQUIRE(Address::ipv4("255.255.255.255") == std::uint32_t(0xffffffff));

        for (const char* name :
             { "server", "10.0.2", "10.0.2.2.", "10.0.2.256", "10.0..2", "10.0.2.0002", "1e1.0.0.1", "", "a.b.c.d" })
        {
            REQUIRE_MESSAGE(!Address::ipv4(name), name);
        }
    }

    void namesFilesOnAServer()
    {
        std::string why;
        const auto http = *Address::parse("http://server:81/updates", Paths(Paths::Style::Classic), &why);
        const auto file = http.under("releases").under("my fix").under("SETUP 1.EXE");

        UPDRAFT_COMPARE(file.path(), std::string("/updates/releases/my%20fix/SETUP%201.EXE"));
        UPDRAFT_COMPARE(file.beside(".sig").text(),
                        std::string("http://server:81/updates/releases/my%20fix/SETUP%201.EXE.sig"));

        const auto gopher = *Address::parse("gopher://server/1/updates", Paths(Paths::Style::Classic), &why);

        UPDRAFT_COMPARE(gopher.under("my fix").path(), std::string("/updates/my fix"));
        UPDRAFT_COMPARE(gopher.text(), std::string("gopher://server/1/updates")); // both are right in a browser
        UPDRAFT_COMPARE(gopher.under("channels.json").text(), std::string("gopher://server/9/updates/channels.json"));
    }

    void installsFromBoth()
    {
        for (const char* url : kBoth)
        {
            Setup setup(url);
            std::string seen;

            setup.m.onRun = [&](const legacy::RunRequest& r)
            {
                std::string why;

                seen = *legacy::Files::read(setup.m, r.file, 1000, &why);
            };

            UPDRAFT_COMPARE(setup.install(), std::string());
            UPDRAFT_COMPARE(seen, std::string("@echo off\r\nrem 1.0.0\r\n"));
            UPDRAFT_COMPARE(setup.server.asked.size(),
                            std::size_t(9)); // four documents, their signatures, and the file
        }
    }

    // Nothing about the machine goes to the server.
    void asksWithoutSayingWhoItIs()
    {
        Setup http(kBoth[0]);
        Setup gopher(kBoth[1]);

        http.install();
        gopher.install();
        UPDRAFT_COMPARE(http.server.last, std::string("server:80"));
        UPDRAFT_COMPARE(
            http.server.asked[0],
            std::string(
                "GET /updates/channels.json HTTP/1.0\r\nHost: server\r\nUser-Agent: Updraft\r\nConnection: close\r\n\r\n"));
        UPDRAFT_COMPARE(gopher.server.last, std::string("server:70"));
        UPDRAFT_COMPARE(gopher.server.asked[0], std::string("/updates/channels.json\r\n"));
    }

    void onePieceAtATime()
    {
        for (const char* url : kBoth)
        {
            Setup setup(url);
            setup.server.piece = 1;

            UPDRAFT_COMPARE(setup.install(), std::string());
        }
    }

    void whatWasChangedOnTheWayIsRefused()
    {
        for (const char* url : kBoth)
        {
            Setup setup(url);

            setup.server.change = [](std::string a)
            {
                const auto at = a.find("rem 1.0.0");
                if (at != std::string::npos)
                {
                    a[at] = 'R';
                }

                return a;
            };

            REQUIRE(contains(setup.install(), "is not the file the publisher approved"));
            REQUIRE(setup.m.runs.empty());

            setup.server.change = [](std::string a)
            {
                const auto at = a.find("\"serial\":1");
                if (at != std::string::npos)
                {
                    a[at + 9] = '2';
                }

                return a;
            };

            REQUIRE(!setup.install().empty());
            REQUIRE(setup.m.runs.empty());
        }
    }

    void aBrokenConnectionInstallsNothing()
    {
        for (const char* url : kBoth)
        {
            Setup setup(url);

            for (const std::size_t after : { 0, 1, 40, 150 })
            {
                setup.server.stopAfter = after;
                REQUIRE(!setup.install().empty());
            }

            REQUIRE(setup.m.runs.empty());
            setup.server.stopAfter = std::size_t(-1);
            UPDRAFT_COMPARE(setup.install(), std::string());
        }

        Setup setup(kBoth[0]); // closed politely, but too early: the length says so

        setup.server.change = [](const std::string& a)
        {
            return a.substr(0, a.size() - 1);
        };

        REQUIRE(contains(setup.install(), "cannot read"));
    }

    // Through a proxy the whole address is asked for; gopher and this computer itself never go through one.
    void asksAProxy()
    {
        Setup currentSetup("http://server:81/updates");
        currentSetup.m.systemProxies = legacy::ProxySettings::fromWindows("ftp=other:21;http=proxy:3128", "*.local");

        currentSetup.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.0 407 Proxy Authentication Required\r\n\r\n");
        };

        REQUIRE(contains(currentSetup.install(), "Settings, Network, Proxy"));
        UPDRAFT_COMPARE(currentSetup.server.last, std::string("proxy:3128"));
        UPDRAFT_COMPARE(
            currentSetup.server.asked[0].substr(0, 65),
            std::string("GET http://server:81/updates/channels.json HTTP/1.0\r\nHost: server").substr(0, 65));
        REQUIRE(!contains(currentSetup.server.asked[0], "Proxy-Authorization"));

        currentSetup.settings.set("proxy", "http://vera:s%3Acret@gate:8080"); // the owner's goes before the system's
        currentSetup.server.asked.clear();
        currentSetup.server.unreachable = true;
        REQUIRE(contains(currentSetup.install(), "Cannot reach the proxy gate: nobody answers"));
        currentSetup.server.unreachable = false;
        currentSetup.install();
        REQUIRE(contains(currentSetup.server.asked[0],
                         "\r\nProxy-Authorization: Basic " + base::Crypto::toBase64("vera:s:cret") + "\r\n"));

        currentSetup.settings.set("proxy", "none");
        currentSetup.install();
        UPDRAFT_COMPARE(currentSetup.server.last, std::string("server:81"));

        for (const char* direct :
             { "http://localhost:81/updates", "http://127.0.0.1/updates", "gopher://server/1/updates" })
        {
            Setup setup(direct);

            setup.settings.set("proxy", "http://gate:8080");
            setup.install();
            REQUIRE_MESSAGE(!contains(setup.server.last, "gate"), direct);
        }
    }

    void whoIsReachedWithoutAProxy()
    {
        using legacy::ProxySettings;
        const auto windows = ProxySettings::fromWindows("http://Proxy.corp:80/", "10.*;*.lab.corp;<local>;169.254/16");

        REQUIRE(windows.http);
        UPDRAFT_COMPARE(windows.http->text(), std::string("proxy.corp:80"));

        for (const char* direct : { "10.1.2.3", "a.lab.corp", "server", "localhost", "127.0.0.9", "169.254.7.7" })
        {
            REQUIRE_MESSAGE(!windows.forServer(direct), direct);
        }

        for (const char* via : { "110.1.2.3", "lab.corp", "server.corp", "169.255.0.1" })
        {
            REQUIRE_MESSAGE(windows.forServer(via), via);
        }

        for (const char* none : { "", "ftp=a:21", "http=a:99999", "http=a b", "https://a:1", "http=:80" })
        {
            const auto bad = ProxySettings::fromWindows(none, "");

            REQUIRE_MESSAGE((!bad.http || std::string(none) == "http=a b"), none);
        }
    }

    // A system that speaks https fetches for itself; everything that arrives is checked as always.
    void letsTheSystemFetch()
    {
        class Text : public legacy::Stream
        {
        public:
            explicit Text(std::string s)
                : m_s(std::move(s))
            {}

            std::ptrdiff_t read(char* to, std::size_t max) override
            {
                const std::size_t n = std::min(max, m_s.size());

                std::memcpy(to, m_s.data(), n);
                m_s.erase(0, n);
                return std::ptrdiff_t(n);
            }

            bool write(const char*, std::size_t) override { return false; }

            bool finish() override { return true; }

        private:
            std::string m_s;
        };

        UpdateFolder folder;
        FakeMachine machine;
        machine.https = true;

        machine.onFetch = [&folder](const Address& a) -> std::unique_ptr<legacy::Stream>
        {
            const bool vendor = a.server() == "acme.example";
            const auto bytes = base::Fs::readFile(
                vendor ? folder.releaseFolder("1.0.0") + "/FIX.BAT" : folder.root() + a.path().substr(8), 1 << 24);

            return bytes ? std::make_unique<Text>(*bytes) : nullptr;
        };

        folder.policy(1);

        const auto change = [](Json& a, Json&)
        {
            a.erase("asset");
            a.set("url", "https://acme.example/dl/fix.bat");
        };

        folder.release("1.0.0", "FIX.BAT", change);

        Json json = folder.settings();

        json.set("source", Json().set("url", "https://server/updates"));

        const auto install = [&]() -> std::string
        {
            std::string why;
            const auto config = legacy::Config::fromJson(json.dump(), Paths(Paths::Style::Posix), &why, true);

            REQUIRE_MESSAGE(config, why);

            const auto engine = legacy::Engine::make(machine, *config, folder.state());

            REQUIRE(engine->open(&why));

            if (!engine->check(&why))
            {
                return why;
            }

            return engine->install("fix", &why) ? std::string() : why;
        };

        REQUIRE(
            contains(install(), "does not name the server acme.example")); // the grant names a vendor's servers, too

        {
            // without a grant the signed address says which server, where the settings allow that
            UpdateFolder none;
            FakeMachine own;
            own.https = true;

            own.onFetch = [&none](const Address& a) -> std::unique_ptr<legacy::Stream>
            {
                const auto bytes =
                    base::Fs::readFile(a.server() == "acme.example" ? none.releaseFolder("1.0.0") + "/FIX.BAT"
                                                                    : none.root() + a.path().substr(8),
                                       1 << 24);

                return bytes ? std::make_unique<Text>(*bytes) : nullptr;
            };

            none.policy(1);

            const auto setForeignUrl = [](Json& a, Json&)
            {
                a.erase("asset");
                a.set("url", "https://acme.example/dl/fix.bat");
            };

            none.release("1.0.0", "FIX.BAT", setForeignUrl);
            none.withdraw("fix");

            Json settings = none.settings();

            settings.set("source", Json().set("url", "https://server/updates"))
                .set("external_installers", Json().set("without_grant", true));

            std::string why;
            const auto engine = legacy::Engine::make(
                own, *legacy::Config::fromJson(settings.dump(), Paths(Paths::Style::Posix), &why, true), none.state());

            REQUIRE_MESSAGE((engine->open(&why) && engine->check(&why) && engine->install("fix", &why)), why);
            UPDRAFT_COMPARE(own.runs.size(), std::size_t(1));
        }

        folder.allowVendor({ "acme.example" });
        json.set("proxy", "http://gate:8080");
        UPDRAFT_COMPARE(install(), std::string());
        UPDRAFT_COMPARE(machine.fetched.back(), std::string("gate:8080 https://acme.example/dl/fix.bat"));
        UPDRAFT_COMPARE(machine.runs.size(), std::size_t(1));
        folder.put(folder.releaseFolder("1.0.0") + "/FIX.BAT", "something else");
        folder.policy(2);

        std::string why;
        const auto again = legacy::Engine::make(
            machine, *legacy::Config::fromJson(json.dump(), Paths(Paths::Style::Posix), &why, true), folder.state());

        REQUIRE((again->open(&why) && again->check(&why)));
        REQUIRE(!again->reinstall("fix", &why));
        REQUIRE(contains(why, "not the file the publisher approved"));
    }

    // https of this client's own: the certificate is asked for before a word is said, and a proxy only passes things
    // on.
    void securesItself()
    {
        Setup setup("http://server/updates");
        setup.m.ownHttps = true;
        std::string why;
        const Paths paths(Paths::Style::Posix);

        const auto from = [&](const char* url)
        {
            return *Address::parse(url, paths, &why, setup.m.speaksHttps());
        };

        REQUIRE(legacy::Files::read(setup.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(setup.server.last, std::string("server:443"));
        UPDRAFT_COMPARE(setup.m.securedFor, std::vector<std::string>{ "server" });
        REQUIRE(contains(setup.server.asked[0], "GET /updates/channels.json HTTP/1.0\r\nHost: server\r\n"));

        setup.server.asked.clear();
        setup.m.useProxy(*legacy::Proxy::parse("http://vera:secret@gate:3128", &why));
        REQUIRE(legacy::Files::read(setup.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(setup.server.last, std::string("gate:3128"));
        REQUIRE(contains(setup.server.asked[0], "CONNECT server:443 HTTP/1.0\r\n"));
        REQUIRE(contains(setup.server.asked[0], "Proxy-Authorization"));
        REQUIRE((contains(setup.server.asked[1], "GET /updates/") &&
                 !contains(setup.server.asked[1], "Authorization"))); // the server never sees the password

        setup.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.0 407 Who are you\r\n\r\n");
        };

        REQUIRE(!legacy::Files::read(setup.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        REQUIRE(contains(why, "The proxy gate: it asks for a name and password"));
        setup.m.useProxy({});
        setup.server.asked.clear();
        setup.m.distrusted = "server";
        REQUIRE(!legacy::Files::read(setup.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(why, std::string("server: its certificate is for another server"));
        REQUIRE(setup.server.asked.empty());
    }

    // An old system's own https may be too old for a server that this client can still reach.
    void helpsASystemWithOldHttps()
    {
        Setup setup("http://server/updates");
        setup.m.https = setup.m.ownHttps = true; // the system's own finds nothing
        std::string why;

        REQUIRE(legacy::Files::read(
            setup.m, *Address::parse("https://server/updates/channels.json", Paths(Paths::Style::Posix), &why, true),
            1 << 20, &why));
        UPDRAFT_COMPARE(setup.m.fetched.size(), std::size_t(1));
        UPDRAFT_COMPARE(setup.m.securedFor.size(), std::size_t(1));
    }

    void followsAServer()
    {
        const auto read = [](Setup& s, const char* url, std::vector<std::string> only = {})
        {
            std::string why;
            auto address = *Address::parse(url, Paths(Paths::Style::Posix), &why, true);

            address.stayOn(std::move(only));
            return legacy::Files::read(s.m, address, 1 << 20, &why) ? std::string() : why;
        };

        const auto sending = [](Setup& s, std::string to)
        {
            s.server.change = [&s, to](const std::string& a)
            {
                return s.server.asked.size() == 1 ? "HTTP/1.1 302 Found\r\nLocation: " + to + "\r\n\r\n" : a;
            };

            s.server.asked.clear();
        };

        Setup setup("http://server/updates");
        setup.m.ownHttps = true;
        const char* kFile = "https://server/old/channels.json";

        sending(setup, "https://cdn.example/updates/channels.json?sig=a%2Fb&t=1");
        UPDRAFT_COMPARE(read(setup, kFile),
                        std::string(
                            // asked for with all of it
                            "cdn.example: it does not have that file (/updates/channels.json?sig=a%2Fb&t=1)"));
        sending(setup, "/updates/channels.json");
        UPDRAFT_COMPARE(read(setup, kFile), std::string());
        sending(setup, "https://cdn.example/updates/channels.json");
        UPDRAFT_COMPARE(read(setup, kFile, { "server", "cdn.example" }), std::string());
        sending(setup, "https://cdn.example/updates/channels.json");
        REQUIRE(contains(read(setup, kFile, { "server" }), "does not allow cdn.example"));

        for (const char* bad :
        {
            "http://server/updates/channels.json", "ftp://server/x", "https://[::1]/x",
            "https://a:b@server/x", "https://server:0/x"
        })
        {
            sending(setup, bad);

            const std::string why = read(setup, kFile);

            REQUIRE_MESSAGE(contains(why, "redirect was refused"), (std::string(bad) + ": " + why));
            UPDRAFT_COMPARE(setup.server.asked.size(), std::size_t(1));
        }

        setup.server.asked.clear();

        setup.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.1 301 Moved\r\nLocation: /round\r\n\r\n");
        };

        REQUIRE(contains(read(setup, kFile), "redirects too many times"));
        UPDRAFT_COMPARE(setup.server.asked.size(), std::size_t(Download::kMostHops + 1));
    }

    void saysWhatWentWrong()
    {
        for (const char* url : kBoth)
        {
            Setup setup(url);
            setup.server.unreachable = true;

            UPDRAFT_COMPARE(setup.install(), std::string("Cannot reach server: nobody answers"));
            setup.server.unreachable = false;
            base::Fs::removeTree(setup.u.releaseFolder("1.0.0"));

            const std::string why = setup.install();

            REQUIRE_MESSAGE(
                contains(why, "server: it does not have that file (/updates/releases/fix/v1.0.0/manifest.json)"), why);
        }

        UpdateFolder folder; // a system without a network
        FakeMachine machine;
        std::string why;

        REQUIRE(!legacy::Files::read(machine, *Address::parse(kBoth[0], Paths(Paths::Style::Posix), &why), 100, &why));
        UPDRAFT_COMPARE(why, std::string("Cannot reach server: this client has no network"));
    }

    void onlyAPlainAnswerCounts()
    {
        const auto length = [](const char* head)
        {
            std::string why;
            const auto currentLength = Download::length(head, &why);

            return currentLength ? std::to_string(*currentLength) : why;
        };

        UPDRAFT_COMPARE(length("HTTP/1.0 200 OK\r\nContent-Length: 12"), std::string("12"));
        UPDRAFT_COMPARE(length("HTTP/1.1 200\r\nContent-length:0"), std::string("0"));
        UPDRAFT_COMPARE(length("HTTP/1.1 200 OK"), std::string("-1"));
        UPDRAFT_COMPARE(length("HTTP/1.1 200 OK\r\nContent-Encoding: identity"), std::string("-1"));
        REQUIRE(contains(length("HTTP/1.1 302 Found\r\nLocation: http://b/"), "source.url"));
        REQUIRE(contains(length("HTTP/1.1 500 Oops"), "500"));
        REQUIRE(contains(length("HTTP/1.1 206 Partial Content\r\nContent-Length: 2"), "206"));
        REQUIRE(contains(length("HTTP/1.1 200 OK\r\nTransfer-Encoding: chunked"), "packs"));
        REQUIRE(contains(length("HTTP/1.1 200 OK\r\nContent-Encoding: gzip"), "packs"));

        for (const char* bad :
        {
            "", "hello", "HTTP/2 200", "HTTP/1.1 2000 OK", "HTTP/1.1 200 OK\r\nContent-Length: -1",
            "HTTP/1.1 200 OK\r\nContent-Length: 1\r\nContent-Length: 2",
            "HTTP/1.1 200 OK\r\nContent-Length: 99999999999999999999", "HTTP/1.1 200 OK\r\nno colon",
            "HTTP/1.1 200 OK\r\nContent-Length:"
        })
        {
            REQUIRE_MESSAGE(length(bad).find_first_not_of("-0123456789") != std::string::npos, bad);
        }
    }

    void anEndlessHeadOrFileStops()
    {
        Setup setup(kBoth[0]);

        setup.server.change = [](const std::string&)
        {
            return "HTTP/1.1 200 OK\r\nX: " + std::string(1 << 20, 'x');
        };

        REQUIRE(contains(setup.install(), "not an answer"));

        setup.server.change = [](const std::string&)
        {
            return "HTTP/1.1 200 OK\r\n\r\n" + std::string(8 << 20, 'x');
        };

        REQUIRE(contains(setup.install(), "too large"));
        setup.server.change = {};
        setup.server.piece = 1; // a byte every ten seconds
        setup.server.secondsPerPiece = 10;
        REQUIRE(!setup.install().empty());
        REQUIRE(setup.server.asked.size() < 5);
        REQUIRE(setup.m.uptime < 3600 + 600);
    }

    // A file may begin with a 3 and still be one.
    void aGopherErrorIsNotAFile()
    {
        REQUIRE(Download::gopherError("3Not here\t\terror.host\t1\r\n.\r\n"));
        REQUIRE(!Download::gopherError("3f7a\n"));
        REQUIRE(!Download::gopherError("{\"serial\":3}"));
        REQUIRE(!Download::gopherError("3 a\nb\tc\td\te"));
        REQUIRE(!Download::gopherError(""));
    }

    // Updates from a branch, packages from the releases: Updraft's own, for a computer without a fleet.
    void goesByAProjectOnGitHub()
    {
        UpdateFolder folder;
        FakeMachine machine;
        std::vector<std::string> asked;

        machine.https = true;

        machine.onFetch = [&](const Address& a) -> std::unique_ptr<legacy::Stream>
        {
            asked.push_back(a.text());

            const std::string branch = "https://raw.githubusercontent.com/acme/tools/updates/";
            const std::string release = "https://github.com/acme/tools/releases/download/v1.0.0/";
            const std::string& text = asked.back();
            const std::string manifest = release + "fix.manifest.json";
            const std::string path =
                text.starts_with(branch)     ? folder.root() + "/" + text.substr(branch.size())
                : text.starts_with(manifest) ? folder.releaseFolder("1.0.0") + "/" + text.substr(release.size() + 4)
                : text.starts_with(release)  ? folder.releaseFolder("1.0.0") + "/" + text.substr(release.size())
                                             : std::string();

            return path.empty() ? nullptr : machine.open(path, false);
        };

        folder.policy(1);
        folder.release("1.0.0");

        Json json = folder.settings();
        std::string why;

        json.set("source", Json()).set("policy_repo", "acme/tools").set("policy_ref", "updates");

        Json::Object own = json.object();

        own.erase("source");

        const auto config = legacy::Config::fromJson(Json(own).dump(), Paths(Paths::Style::Posix), &why, true);

        REQUIRE_MESSAGE(config, why);

        const auto engine = legacy::Engine::make(machine, *config, folder.state());

        REQUIRE_MESSAGE((engine->open(&why) && engine->check(&why) && engine->install("fix", &why)),
                        (why + (asked.empty() ? "" : " " + asked.back())));

        for (const char* bad : { "acme", "acme/", "/tools", "acme/to ols", "acme/tools/x", "../tools", "acme/.." })
        {
            REQUIRE_MESSAGE(!legacy::Config::fromJson(Json(own).set("policy_repo", bad).dump(),
                                                      Paths(Paths::Style::Posix), &why, true),
                            bad);
        }

        REQUIRE(!legacy::Config::fromJson(Json(own).dump(), Paths(Paths::Style::Posix), &why, false)); // no https
        REQUIRE(!legacy::Config::fromJson(Json(own).set("source", Json().set("url", "https://a/b")).dump(),
                                          Paths(Paths::Style::Posix), &why, true));
    }

    // Without settings it keeps itself up to date, and the window can say no to that.
    void aComputerWithoutSettings()
    {
        UpdateFolder folder;
        FakeMachine machine;
        std::string why;

        REQUIRE(!legacy::CentralSettings::load(machine, folder.state(), false, &why));
        UPDRAFT_COMPARE(why, std::string(legacy::CentralSettings::kNoneYet)); // a system without https
        machine.https = true;

        const auto config = legacy::CentralSettings::load(machine, folder.state(), false, &why);

        REQUIRE_MESSAGE(config, why);
        REQUIRE((config->selfUpdate && config->releases && !config->report.server && config->products.empty()));
        REQUIRE_MESSAGE(config->updates.text().starts_with("https://raw.githubusercontent.com/"),
                        config->updates.text());

        const std::string file = legacy::CentralSettings::fileOf(machine, folder.state());

        REQUIRE(!base::Fs::existsAny(file)); // and nothing was written for it
    }
};

UPDRAFT_CASE(TstLegacyNetwork, readsAddresses)
UPDRAFT_CASE(TstLegacyNetwork, readsNumbers)
UPDRAFT_CASE(TstLegacyNetwork, namesFilesOnAServer)
UPDRAFT_CASE(TstLegacyNetwork, installsFromBoth)
UPDRAFT_CASE(TstLegacyNetwork, asksWithoutSayingWhoItIs)
UPDRAFT_CASE(TstLegacyNetwork, onePieceAtATime)
UPDRAFT_CASE(TstLegacyNetwork, whatWasChangedOnTheWayIsRefused)
UPDRAFT_CASE(TstLegacyNetwork, aBrokenConnectionInstallsNothing)
UPDRAFT_CASE(TstLegacyNetwork, asksAProxy)
UPDRAFT_CASE(TstLegacyNetwork, whoIsReachedWithoutAProxy)
UPDRAFT_CASE(TstLegacyNetwork, letsTheSystemFetch)
UPDRAFT_CASE(TstLegacyNetwork, goesByAProjectOnGitHub)
UPDRAFT_CASE(TstLegacyNetwork, aComputerWithoutSettings)
UPDRAFT_CASE(TstLegacyNetwork, securesItself)
UPDRAFT_CASE(TstLegacyNetwork, helpsASystemWithOldHttps)
UPDRAFT_CASE(TstLegacyNetwork, followsAServer)
UPDRAFT_CASE(TstLegacyNetwork, saysWhatWentWrong)
UPDRAFT_CASE(TstLegacyNetwork, onlyAPlainAnswerCounts)
UPDRAFT_CASE(TstLegacyNetwork, anEndlessHeadOrFileStops)
UPDRAFT_CASE(TstLegacyNetwork, aGopherErrorIsNotAFile)
