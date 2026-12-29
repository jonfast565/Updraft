// The real updraftfleetd executable: its command line, the "listening on" line, a request, a clean SIGTERM.
#include "support/Answered.h"
#include "support/Process.h"
#include "support/TcpSocket.h"
#include "support/TempDir.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "support/TextOps.h"
#include "support/Wait.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/LocalServers.h"

#include <algorithm>
#include <csignal>
#include <cstdint>
#include <string>
#include <vector>
#ifndef _WIN32
#include <unistd.h>
#endif

class TstFleetServerBin
{
    static std::string get(std::uint16_t port, const std::string& path, const std::string& token = {})
    {
        return send(port, "GET " + path + " HTTP/1.1\r\n" +
                              (token.empty() ? std::string() : "Authorization: Bearer " + token + "\r\n") + "\r\n");
    }

    static std::string send(std::uint16_t port, const std::string& request)
    {
        ::updraft::test::TcpSocket s;

        s.connectToHost(std::string("127.0.0.1"), port);

        if (!s.waitForConnected(5000))
        {
            return {};
        }

        s.write(request);

        std::string answer;

        while (s.waitForReadyRead(5000))
        {
            answer += s.readAll();
        }

        return answer;
    }

    static std::uint16_t portOf(const std::string& line)
    {
        return std::uint16_t(::updraft::test::TextOps::toUInt(
            ::updraft::test::TextOps::mid(line, static_cast<std::int64_t>(line.rfind(':')) + 1)));
    }

    // An admin made as the owner of a server makes the first one, on its database.
    static void makeAdmin(const std::string& database)
    {
        const auto made = ::updraft::test::Answered::run(
            FLEET_SERVER_BIN, { "user", "add", "root", "--role", "admin", "--data", database },
            std::string(kPassword) + "\n");

        REQUIRE_MESSAGE(made.exitCode == 0, (made.output + made.errorOutput));
    }

    static std::string signIn(std::uint16_t port)
    {
        const std::string body = std::string(R"({"user":"root","password":")") + kPassword + "\"}";
        const std::string answer =
            send(port, "POST /admin/session HTTP/1.1\r\nContent-Type: application/json\r\nContent-Length: " +
                           std::to_string(body.size()) + "\r\n\r\n" + body);
        const auto json = ::updraft::base::Json::parse(answer.substr(answer.find("\r\n\r\n") + 4));

        REQUIRE_MESSAGE((json && (*json)["token"].isString()), answer);
        return (*json)["token"].asString();
    }

    static constexpr const char* kPassword = "made up for tests";

public:
    void servesAndStopsOnSigterm()
    {
        const ::updraft::test::TempDir dir;
        const std::string database = dir.filePath("fleet.sqlite");
        ::updraft::test::Process p;

        p.start(std::string(FLEET_SERVER_BIN), { "--port", "0", "--data", database });
        REQUIRE(p.waitForStarted());
        UPDRAFT_TRY(p.canReadLine(), 10000);

        const std::string line = ::updraft::base::Text::trimmed(p.readLine());

        REQUIRE_MESSAGE(line.starts_with("listening on http://127.0.0.1:"), line.c_str());

        const std::uint16_t port = portOf(line);

        REQUIRE(port > 0);
        REQUIRE(get(port, "/health").starts_with("HTTP/1.1 200"));
        makeAdmin(database); // while it runs
        REQUIRE(get(port, "/admin/fleet", signIn(port)).starts_with("HTTP/1.1 200"));
        REQUIRE(get(port, "/admin/fleet", "nope").starts_with("HTTP/1.1 401"));
#ifdef _WIN32
        p.kill(); // no SIGTERM: the graceful stop is a POSIX check
        REQUIRE(p.waitForFinished(10000));
#else
        ::kill(pid_t(p.processId()), SIGTERM);
        REQUIRE(p.waitForFinished(10000));
        UPDRAFT_COMPARE(p.exitStatus(), ::updraft::test::Process::NormalExit);
        UPDRAFT_COMPARE(p.exitCode(), 0);
#endif
    }

#ifndef _WIN32
    // The console on this computer finds it by the note, which goes when the server does.
    void isFoundOnThisComputerWhileItRuns()
    {
        const std::string port = std::to_string(20000 + ::getpid() % 20000);
        const std::string url = "http://127.0.0.1:" + port;

        const auto isFound = [&url]
        {
            const auto running = updraft::fleet::LocalServers::system().running();

            return std::ranges::find(running, url) != running.end();
        };

        ::updraft::test::Process p;

        p.start(std::string(FLEET_SERVER_BIN), { "--port", port });
        REQUIRE(p.waitForStarted());
        UPDRAFT_TRY(isFound(), 10000);
        ::kill(pid_t(p.processId()), SIGTERM);
        REQUIRE(p.waitForFinished(10000));
        REQUIRE(!isFound());
    }
#endif

    // An upgraded server keeps everything and says so once at start; an owner who chose is not told again.
    void namesWhatItKeepsForever()
    {
        const auto notes = [](std::vector<std::string> args)
        {
            ::updraft::test::Process p;

            args.insert(args.begin(), { "--port", "0" });
            p.start(std::string(FLEET_SERVER_BIN), args);
            UPDRAFT_TRY(p.canReadLine(), 10000);
            ::updraft::test::Wait::wait(200); // the notes follow the first line

            const std::string text = p.readAllStandardError();

            p.kill();
            REQUIRE(p.waitForFinished(10000));
            return text;
        };

        const std::string upgraded = notes({});

        REQUIRE_MESSAGE(::updraft::base::Text::contains(upgraded, "--keep-output-days 30"), upgraded.c_str());
        REQUIRE(::updraft::base::Text::contains(upgraded, "0 keeps everything"));
        REQUIRE(::updraft::base::Text::contains(upgraded, "nobody can sign in")); // nor why the console gets nowhere

        const std::string chosen = notes(
        {
            "--keep-output-days", "30", "--keep-reports-days", "0", "--keep-commands-days", "90", "--keep-audit-days",
            "0"
        });

        REQUIRE_MESSAGE(!::updraft::base::Text::contains(chosen, "--keep-"), chosen.c_str());
    }

    void aWebhookWithoutASecretDoesNotStart()
    {
        ::updraft::test::Process p;

        p.start(std::string(FLEET_SERVER_BIN),
                { "--port", "0", "--webhook", "https://hooks.example.com/TOKEN-IN-PATH" });
        REQUIRE(p.waitForFinished(10000));
        UPDRAFT_COMPARE(p.exitCode(), 1);

        const std::string text = p.readAllStandardError();

        REQUIRE(::updraft::base::Text::contains(text, "secret"));
        REQUIRE(!::updraft::base::Text::contains(text, "TOKEN-IN-PATH"));
    }

    void desktopRelayIsOptIn()
    {
        const ::updraft::test::TempDir dir;
        const std::string database = dir.filePath("fleet.sqlite");
        ::updraft::test::Process p;

        p.start(std::string(FLEET_SERVER_BIN), { "--port", "0", "--data", database, "--desk" });
        REQUIRE(p.waitForStarted());
        UPDRAFT_TRY(p.canReadLine(), 10000);

        const std::uint16_t port = portOf(::updraft::base::Text::trimmed(p.readLine()));

        UPDRAFT_TRY(p.canReadLine(), 10000);

        const std::string relay = ::updraft::base::Text::trimmed(p.readLine());

        REQUIRE_MESSAGE(relay.starts_with("desktop relay on ws://127.0.0.1:"), relay);
        REQUIRE(get(port, "/admin/desk").starts_with("HTTP/1.1 401"));
        makeAdmin(database);
        REQUIRE(get(port, "/admin/desk", signIn(port)).find("\"port\":" + std::to_string(portOf(relay))) !=
                std::string::npos);
        REQUIRE(get(portOf(relay), "/v1/desk/" + std::string(32, 'a') + "/viewer").starts_with("HTTP/1.1 400"));
        p.kill();
        REQUIRE(p.waitForFinished(10000));
    }

    void saysWhereUpdatesAre()
    {
        ::updraft::test::TempDir dir;

        REQUIRE(::updraft::base::Fs::writeFileAtomic(dir.filePath("channels.json"), "{}"));

        ::updraft::test::Process p;

        p.start(std::string(FLEET_SERVER_BIN),
                { "--port", "0", "--updates", dir.path(), "--updates-port", "0", "--gopher-port", "0" });

        const auto line = [&p]
        {
            UPDRAFT_TRY(p.canReadLine(), 10000);
            return ::updraft::base::Text::trimmed(p.readLine());
        };

        REQUIRE(line().starts_with("listening on "));
        REQUIRE(line().starts_with("updates on http://127.0.0.1:"));

        const std::string http = line();
        const std::string gopher = line();

        REQUIRE_MESSAGE((gopher.starts_with("updates on gopher://127.0.0.1:") && gopher.ends_with("/1/updates")),
                        gopher);

        const std::uint16_t port = std::uint16_t(std::stoi(http.substr(http.rfind(':') + 1)));

        REQUIRE(get(port, "/updates/channels.json").ends_with("\r\n\r\n{}"));
        p.kill();
        REQUIRE(p.waitForFinished(10000));
    }

    void refusesBadCommandLines()
    {
        const std::vector<std::vector<std::string>> bad =
        {
            { "--port", "70000" },
            { "--port", "x" },
            { "--nope" },
            { "--admin-token-file", "/nowhere/token" },
            { "--port" },
            { "stray" },
            { "--port", "1", "--port", "2" },
            { "--desk-port", "x" },
            { "--gopher-port", "0" },
            { "--updates", "/", "--updates-port", "x" },
            { "--updates", "/", "--updates-bind", "::1" },
            { "--desk-url", "wss://x" },
            { "--tls", "c.pem" },
            { "--keep-output-days", "x" },
            { "--keep-audit-days", "-1" },
            { "--keep-reports-days", "29" },
            { "--keep-commands-days", "7" },
            { "--max-output-mib", "1.5" },
            { "--webhook-secret-file", "/nowhere/secret" },
            { "--webhook-secret", "on-the-command-line" }
        };

        for (const std::vector<std::string>& args : bad)
        {
            ::updraft::test::Process p;

            p.start(std::string(FLEET_SERVER_BIN), args);
            REQUIRE(p.waitForFinished(10000));
            UPDRAFT_COMPARE(p.exitCode(), 2);
            REQUIRE_MESSAGE(p.readAllStandardError().starts_with("error: "),
                            (::updraft::base::Text::join(args, std::string(1, ' '))).c_str());
        }

        ::updraft::test::Process help;

        help.start(std::string(FLEET_SERVER_BIN), { "--help" });
        REQUIRE(help.waitForFinished(10000));
        UPDRAFT_COMPARE(help.exitCode(), 0);

        const std::string text = help.readAllStandardOutput();

        REQUIRE(::updraft::base::Text::contains(text, "--metrics-token-file <file>"));
        REQUIRE(!::updraft::base::Text::contains(text, "admin-token"));
    }
};

UPDRAFT_CASE(TstFleetServerBin, servesAndStopsOnSigterm)
#ifndef _WIN32
UPDRAFT_CASE(TstFleetServerBin, isFoundOnThisComputerWhileItRuns)
#endif
UPDRAFT_CASE(TstFleetServerBin, namesWhatItKeepsForever)
UPDRAFT_CASE(TstFleetServerBin, aWebhookWithoutASecretDoesNotStart)
UPDRAFT_CASE(TstFleetServerBin, saysWhereUpdatesAre)
UPDRAFT_CASE(TstFleetServerBin, refusesBadCommandLines)
UPDRAFT_CASE(TstFleetServerBin, desktopRelayIsOptIn)
