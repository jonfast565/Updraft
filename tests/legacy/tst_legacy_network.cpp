// Updates over HTTP and gopher: the same rules as for a folder, whatever the server says or leaves out.
#include "updraft/legacy/Download.h"
#include "updraft/legacy/Files.h"
#include "updraft/legacy/Release.h"
#include "updraft/base/Url.h"

#include "LegacyFixture.h"

#include <algorithm>
#include <cstring>

using namespace updraft;
using base::Json;
using legacy::Address;
using legacy::Download;
using legacy::Paths;
using test::FakeMachine;
using test::UpdateFolder;

// A server that hands out a folder and answers as it is told to.
class FakeServer
{
public:
    explicit FakeServer(std::string root)
        : m_root(std::move(root))
    {}

    void serve(FakeMachine& m)
    {
        m.onConnect = [this, &m](const std::string& server, int port,
                                 std::string* why) -> std::unique_ptr<legacy::Stream>
        {
            last = server + ":" + std::to_string(port);

            if (unreachable)
            {
                *why = "nobody answers";
                return nullptr;
            }

            return std::make_unique<Connection>(*this, m);
        };
    }

    std::string last;               // who was asked
    std::vector<std::string> asked; // what for, as sent
    bool unreachable = false;
    std::size_t piece = 1000; // bytes that arrive at once
    int secondsPerPiece = 0;
    std::size_t stopAfter = std::size_t(-1);               // the connection breaks off after this many bytes
    std::function<std::string(const std::string&)> change; // the whole answer, on its way out

private:
    class Connection : public legacy::Stream
    {
    public:
        Connection(FakeServer& s, FakeMachine& m)
            : m_s(s),
              m_m(m)
        {}

        bool write(const char* from, std::size_t n) override
        {
            m_s.asked.emplace_back(from, n);
            m_answer = m_s.answer(m_s.asked.back());

            if (m_s.change)
            {
                m_answer = m_s.change(m_answer);
            }

            m_at = 0;
            return true;
        }

        std::ptrdiff_t read(char* to, std::size_t max) override
        {
            m_m.uptime += m_s.secondsPerPiece;

            if (m_at >= m_s.stopAfter)
            {
                return -1;
            }

            const std::size_t n = std::min({ max, m_s.piece, m_answer.size() - m_at, m_s.stopAfter - m_at });
            std::memcpy(to, m_answer.data() + m_at, n);
            m_at += n;
            return std::ptrdiff_t(n);
        }

        bool finish() override { return true; }

    private:
        FakeServer& m_s;
        FakeMachine& m_m;
        std::string m_answer;
        std::size_t m_at = 0;
    };

    std::string answer(const std::string& request) const
    {
        const bool http = request.compare(0, 4, "GET ") == 0;
        const std::string path =
            http ? request.substr(4, request.find(' ', 4) - 4) : request.substr(0, request.find('\r'));

        if (request.compare(0, 8, "CONNECT ") == 0)
        {
            return "HTTP/1.0 200 Connection established\r\n\r\n";
        }

        const auto bytes = path.compare(0, 8, "/updates") == 0
                               ? base::Fs::readFile(m_root + base::Url::percentDecode(path.substr(8)), 1 << 24)
                               : std::nullopt;

        if (!http)
        {
            return bytes ? *bytes : "3Not here\t\terror.host\t1\r\n.\r\n";
        }

        if (!bytes)
        {
            return "HTTP/1.1 404 Not Found\r\nContent-Length: 4\r\n\r\ngone";
        }

        return "HTTP/1.1 200 OK\r\nContent-Type: application/octet-stream\r\nContent-Length: " +
               std::to_string(bytes->size()) + "\r\n\r\n" + *bytes;
    }

    std::string m_root;
};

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
            legacy::Engine e(m, u.config(settings), u.state());
            std::string why;
            REQUIRE_MESSAGE(e.open(&why), why);

            if (!e.check(&why))
            {
                return why;
            }

            return e.install("fix", &why) ? std::string() : why;
        }

        UpdateFolder u;
        FakeMachine m;
        FakeServer server;
        Json settings;
    };

    static std::string address(const char* url)
    {
        std::string why;
        const auto a = Address::parse(url, Paths(Paths::Style::Windows), &why);
        return a ? a->server() + "|" + std::to_string(a->port()) + "|" + a->path() : why;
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
            Setup s(url);
            std::string seen;
            s.m.onRun = [&](const legacy::RunRequest& r)
            {
                std::string why;
                seen = *legacy::Files::read(s.m, r.file, 1000, &why);
            };

            UPDRAFT_COMPARE(s.install(), std::string());
            UPDRAFT_COMPARE(seen, std::string("@echo off\r\nrem 1.0.0\r\n"));
            UPDRAFT_COMPARE(s.server.asked.size(), std::size_t(9)); // four documents, their signatures, and the file
        }
    }

    // Nothing about the machine goes to the server.
    void asksWithoutSayingWhoItIs()
    {
        Setup http(kBoth[0]), gopher(kBoth[1]);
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
            Setup s(url);
            s.server.piece = 1;
            UPDRAFT_COMPARE(s.install(), std::string());
        }
    }

    void whatWasChangedOnTheWayIsRefused()
    {
        for (const char* url : kBoth)
        {
            Setup s(url);
            s.server.change = [](std::string a)
            {
                const auto at = a.find("rem 1.0.0");
                if (at != std::string::npos)
                {
                    a[at] = 'R';
                }

                return a;
            };

            REQUIRE(contains(s.install(), "is not the file the publisher approved"));
            REQUIRE(s.m.runs.empty());
            s.server.change = [](std::string a)
            {
                const auto at = a.find("\"serial\":1");
                if (at != std::string::npos)
                {
                    a[at + 9] = '2';
                }

                return a;
            };

            REQUIRE(!s.install().empty());
            REQUIRE(s.m.runs.empty());
        }
    }

    void aBrokenConnectionInstallsNothing()
    {
        for (const char* url : kBoth)
        {
            Setup s(url);

            for (const std::size_t after : { 0, 1, 40, 150 })
            {
                s.server.stopAfter = after;
                REQUIRE(!s.install().empty());
            }

            REQUIRE(s.m.runs.empty());
            s.server.stopAfter = std::size_t(-1);
            UPDRAFT_COMPARE(s.install(), std::string());
        }

        Setup s(kBoth[0]); // closed politely, but too early: the length says so
        s.server.change = [](const std::string& a)
        {
            return a.substr(0, a.size() - 1);
        };

        REQUIRE(contains(s.install(), "cannot read"));
    }

    // Through a proxy the whole address is asked for; gopher and this computer itself never go through one.
    void asksAProxy()
    {
        Setup x("http://server:81/updates");
        x.m.systemProxies = legacy::ProxySettings::fromWindows("ftp=other:21;http=proxy:3128", "*.local");
        x.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.0 407 Proxy Authentication Required\r\n\r\n");
        };

        REQUIRE(contains(x.install(), "Settings, Network, Proxy"));
        UPDRAFT_COMPARE(x.server.last, std::string("proxy:3128"));
        UPDRAFT_COMPARE(
            x.server.asked[0].substr(0, 65),
            std::string("GET http://server:81/updates/channels.json HTTP/1.0\r\nHost: server").substr(0, 65));
        REQUIRE(!contains(x.server.asked[0], "Proxy-Authorization"));

        x.settings.set("proxy", "http://vera:s%3Acret@gate:8080"); // the owner's goes before the system's
        x.server.asked.clear();
        x.server.unreachable = true;
        REQUIRE(contains(x.install(), "Cannot reach the proxy gate: nobody answers"));
        x.server.unreachable = false;
        x.install();
        REQUIRE(contains(x.server.asked[0],
                         "\r\nProxy-Authorization: Basic " + base::Crypto::toBase64("vera:s:cret") + "\r\n"));

        x.settings.set("proxy", "none");
        x.install();
        UPDRAFT_COMPARE(x.server.last, std::string("server:81"));

        for (const char* direct :
             { "http://localhost:81/updates", "http://127.0.0.1/updates", "gopher://server/1/updates" })
        {
            Setup y(direct);
            y.settings.set("proxy", "http://gate:8080");
            y.install();
            REQUIRE_MESSAGE(!contains(y.server.last, "gate"), direct);
        }
    }

    void whoIsReachedWithoutAProxy()
    {
        using legacy::ProxySettings;
        const auto s = ProxySettings::fromWindows("http://Proxy.corp:80/", "10.*;*.lab.corp;<local>;169.254/16");
        REQUIRE(s.http);
        UPDRAFT_COMPARE(s.http->text(), std::string("proxy.corp:80"));

        for (const char* direct : { "10.1.2.3", "a.lab.corp", "server", "localhost", "127.0.0.9", "169.254.7.7" })
        {
            REQUIRE_MESSAGE(!s.forServer(direct), direct);
        }

        for (const char* via : { "110.1.2.3", "lab.corp", "server.corp", "169.255.0.1" })
        {
            REQUIRE_MESSAGE(s.forServer(via), via);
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

        UpdateFolder u;
        FakeMachine m;
        m.https = true;
        m.onFetch = [&u](const Address& a) -> std::unique_ptr<legacy::Stream>
        {
            const bool vendor = a.server() == "acme.example";
            const auto bytes = base::Fs::readFile(
                vendor ? u.releaseFolder("1.0.0") + "/FIX.BAT" : u.root() + a.path().substr(8), 1 << 24);
            return bytes ? std::make_unique<Text>(*bytes) : nullptr;
        };

        u.policy(1);
        u.release("1.0.0", "FIX.BAT",
                  [](Json& a, Json&)
                  {
                      a.erase("asset");
                      a.set("url", "https://acme.example/dl/fix.bat");
                  });
        Json c = u.settings();
        c.set("source", Json().set("url", "https://server/updates"));
        const auto install = [&]() -> std::string
        {
            std::string why;
            const auto config = legacy::Config::fromJson(c.dump(), Paths(Paths::Style::Posix), &why, true);
            REQUIRE_MESSAGE(config, why);
            legacy::Engine e(m, *config, u.state());
            REQUIRE(e.open(&why));

            if (!e.check(&why))
            {
                return why;
            }

            return e.install("fix", &why) ? std::string() : why;
        };

        REQUIRE(
            contains(install(), "does not name the server acme.example")); // the grant names a vendor's servers, too

        { // without a grant the signed address says which server, where the settings allow that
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
            none.release("1.0.0", "FIX.BAT",
                         [](Json& a, Json&)
                         {
                             a.erase("asset");
                             a.set("url", "https://acme.example/dl/fix.bat");
                         });
            none.withdraw("fix");
            Json o = none.settings();
            o.set("source", Json().set("url", "https://server/updates"))
                .set("external_installers", Json().set("without_grant", true));
            std::string why;
            legacy::Engine e(own, *legacy::Config::fromJson(o.dump(), Paths(Paths::Style::Posix), &why, true),
                             none.state());
            REQUIRE_MESSAGE((e.open(&why) && e.check(&why) && e.install("fix", &why)), why);
            UPDRAFT_COMPARE(own.runs.size(), std::size_t(1));
        }

        u.allowVendor({ "acme.example" });
        c.set("proxy", "http://gate:8080");
        UPDRAFT_COMPARE(install(), std::string());
        UPDRAFT_COMPARE(m.fetched.back(), std::string("gate:8080 https://acme.example/dl/fix.bat"));
        UPDRAFT_COMPARE(m.runs.size(), std::size_t(1));
        u.put(u.releaseFolder("1.0.0") + "/FIX.BAT", "something else");
        u.policy(2);
        std::string why;
        legacy::Engine again(m, *legacy::Config::fromJson(c.dump(), Paths(Paths::Style::Posix), &why, true), u.state());
        REQUIRE((again.open(&why) && again.check(&why)));
        REQUIRE(!again.reinstall("fix", &why));
        REQUIRE(contains(why, "not the file the publisher approved"));
    }

    // https of this client's own: the certificate is asked for before a word is said, and a proxy only passes things on.
    void securesItself()
    {
        Setup s("http://server/updates");
        s.m.ownHttps = true;
        std::string why;
        const Paths paths(Paths::Style::Posix);
        const auto from = [&](const char* url)
        {
            return *Address::parse(url, paths, &why, s.m.speaksHttps());
        };

        REQUIRE(legacy::Files::read(s.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(s.server.last, std::string("server:443"));
        UPDRAFT_COMPARE(s.m.securedFor, std::vector<std::string>{ "server" });
        REQUIRE(contains(s.server.asked[0], "GET /updates/channels.json HTTP/1.0\r\nHost: server\r\n"));

        s.server.asked.clear();
        s.m.useProxy(*legacy::Proxy::parse("http://vera:secret@gate:3128", &why));
        REQUIRE(legacy::Files::read(s.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(s.server.last, std::string("gate:3128"));
        REQUIRE(contains(s.server.asked[0], "CONNECT server:443 HTTP/1.0\r\n"));
        REQUIRE(contains(s.server.asked[0], "Proxy-Authorization"));
        REQUIRE((contains(s.server.asked[1], "GET /updates/") &&
                 !contains(s.server.asked[1], "Authorization"))); // the server never sees the password

        s.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.0 407 Who are you\r\n\r\n");
        };

        REQUIRE(!legacy::Files::read(s.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        REQUIRE(contains(why, "The proxy gate: it asks for a name and password"));
        s.m.useProxy({});
        s.server.asked.clear();
        s.m.distrusted = "server";
        REQUIRE(!legacy::Files::read(s.m, from("https://server/updates/channels.json"), 1 << 20, &why));
        UPDRAFT_COMPARE(why, std::string("server: its certificate is for another server"));
        REQUIRE(s.server.asked.empty());
    }

    // An old system's own https may be too old for a server that this client can still reach.
    void helpsASystemWithOldHttps()
    {
        Setup s("http://server/updates");
        s.m.https = s.m.ownHttps = true; // the system's own finds nothing
        std::string why;
        REQUIRE(legacy::Files::read(
            s.m, *Address::parse("https://server/updates/channels.json", Paths(Paths::Style::Posix), &why, true),
            1 << 20, &why));
        UPDRAFT_COMPARE(s.m.fetched.size(), std::size_t(1));
        UPDRAFT_COMPARE(s.m.securedFor.size(), std::size_t(1));
    }

    void followsAServer()
    {
        const auto read = [](Setup& s, const char* url, std::vector<std::string> only = {})
        {
            std::string why;
            auto a = *Address::parse(url, Paths(Paths::Style::Posix), &why, true);
            a.stayOn(std::move(only));
            return legacy::Files::read(s.m, a, 1 << 20, &why) ? std::string() : why;
        };

        const auto sending = [](Setup& s, std::string to)
        {
            s.server.change = [&s, to](const std::string& a)
            {
                return s.server.asked.size() == 1 ? "HTTP/1.1 302 Found\r\nLocation: " + to + "\r\n\r\n" : a;
            };

            s.server.asked.clear();
        };

        Setup s("http://server/updates");
        s.m.ownHttps = true;
        const char* kFile = "https://server/old/channels.json";
        sending(s, "https://cdn.example/updates/channels.json?sig=a%2Fb&t=1");
        UPDRAFT_COMPARE(
            read(s, kFile),
            std::string(
                "cdn.example: it does not have that file (/updates/channels.json?sig=a%2Fb&t=1)")); // asked for with all of it
        sending(s, "/updates/channels.json");
        UPDRAFT_COMPARE(read(s, kFile), std::string());
        sending(s, "https://cdn.example/updates/channels.json");
        UPDRAFT_COMPARE(read(s, kFile, { "server", "cdn.example" }), std::string());
        sending(s, "https://cdn.example/updates/channels.json");
        REQUIRE(contains(read(s, kFile, { "server" }), "does not allow cdn.example"));

        for (const char* bad :
        {
            "http://server/updates/channels.json", "ftp://server/x", "https://[::1]/x",
            "https://a:b@server/x", "https://server:0/x"
        })
        {
            sending(s, bad);
            const std::string why = read(s, kFile);
            REQUIRE_MESSAGE(contains(why, "redirect was refused"), (std::string(bad) + ": " + why));
            UPDRAFT_COMPARE(s.server.asked.size(), std::size_t(1));
        }

        s.server.asked.clear();
        s.server.change = [](const std::string&)
        {
            return std::string("HTTP/1.1 301 Moved\r\nLocation: /round\r\n\r\n");
        };

        REQUIRE(contains(read(s, kFile), "redirects too many times"));
        UPDRAFT_COMPARE(s.server.asked.size(), std::size_t(Download::kMostHops + 1));
    }

    void saysWhatWentWrong()
    {
        for (const char* url : kBoth)
        {
            Setup s(url);
            s.server.unreachable = true;
            UPDRAFT_COMPARE(s.install(), std::string("Cannot reach server: nobody answers"));
            s.server.unreachable = false;
            base::Fs::removeTree(s.u.releaseFolder("1.0.0"));
            const std::string why = s.install();
            REQUIRE_MESSAGE(
                contains(why, "server: it does not have that file (/updates/releases/fix/v1.0.0/manifest.json)"), why);
        }

        UpdateFolder u; // a system without a network
        FakeMachine m;
        std::string why;
        REQUIRE(!legacy::Files::read(m, *Address::parse(kBoth[0], Paths(Paths::Style::Posix), &why), 100, &why));
        UPDRAFT_COMPARE(why, std::string("Cannot reach server: this client has no network"));
    }

    void onlyAPlainAnswerCounts()
    {
        const auto length = [](const char* head)
        {
            std::string why;
            const auto n = Download::length(head, &why);
            return n ? std::to_string(*n) : why;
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
        Setup s(kBoth[0]);
        s.server.change = [](const std::string&)
        {
            return "HTTP/1.1 200 OK\r\nX: " + std::string(1 << 20, 'x');
        };

        REQUIRE(contains(s.install(), "not an answer"));
        s.server.change = [](const std::string&)
        {
            return "HTTP/1.1 200 OK\r\n\r\n" + std::string(8 << 20, 'x');
        };

        REQUIRE(contains(s.install(), "too large"));
        s.server.change = {};
        s.server.piece = 1; // a byte every ten seconds
        s.server.secondsPerPiece = 10;
        REQUIRE(!s.install().empty());
        REQUIRE(s.server.asked.size() < 5);
        REQUIRE(s.m.uptime < 3600 + 600);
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
UPDRAFT_CASE(TstLegacyNetwork, securesItself)
UPDRAFT_CASE(TstLegacyNetwork, helpsASystemWithOldHttps)
UPDRAFT_CASE(TstLegacyNetwork, followsAServer)
UPDRAFT_CASE(TstLegacyNetwork, saysWhatWentWrong)
UPDRAFT_CASE(TstLegacyNetwork, onlyAPlainAnswerCounts)
UPDRAFT_CASE(TstLegacyNetwork, anEndlessHeadOrFileStops)
UPDRAFT_CASE(TstLegacyNetwork, aGopherErrorIsNotAFile)
