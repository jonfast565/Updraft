// The real updraft-fleet-server executable: its command line, the "listening on" line, a request, a clean SIGTERM.
#include "Test.h"

#include <csignal>
#include "ChildProcess.h"
#include "Sockets.h"
#include "TextOps.h"
#include "updraft/base/Text.h"
#include <cstdint>
#include <string>
#include <vector>

class TstFleetServerBin {
    static std::string get(std::uint16_t port, const std::string &path, const std::string &token = {})
    {
        ::updraft::test::TcpSocket s;
        s.connectToHost(std::string("127.0.0.1"), port);
        if (!s.waitForConnected(5000)) return {};
        s.write("GET " + path + " HTTP/1.1\r\n" + (token.empty() ? std::string() : "Authorization: Bearer " + token + "\r\n") + "\r\n");
        std::string answer;
        while (s.waitForReadyRead(5000)) answer += s.readAll();
        return answer;
    }

public:
    void servesAndStopsOnSigterm()
    {
        ::updraft::test::Process p;
        p.start(std::string(FLEET_SERVER_BIN), {"--port", "0", "--admin-token", "ADMIN", "--report-token=AGENTS"});
        REQUIRE(p.waitForStarted());
        UPDRAFT_TRY(p.canReadLine(), 10000);
        const std::string line = ::updraft::base::Text::trimmed(p.readLine());
        REQUIRE_MESSAGE(line.starts_with("listening on http://127.0.0.1:"), line.c_str());
        const std::uint16_t port = std::uint16_t(::updraft::test::TextOps::toUInt(::updraft::test::TextOps::mid(line, static_cast<std::int64_t>(line.rfind(':')) + 1)));
        REQUIRE(port > 0);
        REQUIRE(get(port, "/health").starts_with("HTTP/1.1 200"));
        REQUIRE(get(port, "/admin/fleet", "ADMIN").starts_with("HTTP/1.1 200"));
        REQUIRE(get(port, "/admin/fleet", "nope").starts_with("HTTP/1.1 401"));
#ifdef _WIN32
        p.kill();   // no SIGTERM: the graceful stop is a POSIX check
        REQUIRE(p.waitForFinished(10000));
#else
        ::kill(pid_t(p.processId()), SIGTERM);
        REQUIRE(p.waitForFinished(10000));
        UPDRAFT_COMPARE(p.exitStatus(), ::updraft::test::Process::NormalExit);
        UPDRAFT_COMPARE(p.exitCode(), 0);
#endif
    }

    void refusesBadCommandLines()
    {
        const std::vector<std::vector<std::string>> bad = {{"--port", "70000"}, {"--port", "x"}, {"--nope"}, {"--port"}, {"stray"},
                                        {"--port", "1", "--port", "2"}, {"--tls", "c.pem"}};
        for (const std::vector<std::string> &args : bad) {
            ::updraft::test::Process p;
            p.start(std::string(FLEET_SERVER_BIN), args);
            REQUIRE(p.waitForFinished(10000));
            UPDRAFT_COMPARE(p.exitCode(), 2);
            REQUIRE_MESSAGE(p.readAllStandardError().starts_with("error: "), (::updraft::base::Text::join(args, std::string(1, ' '))).c_str());
        }
        ::updraft::test::Process help;
        help.start(std::string(FLEET_SERVER_BIN), {"--help"});
        REQUIRE(help.waitForFinished(10000));
        UPDRAFT_COMPARE(help.exitCode(), 0);
        REQUIRE(::updraft::base::Text::contains(help.readAllStandardOutput(), "--report-token <token>"));
    }
};

UPDRAFT_CASE(TstFleetServerBin, servesAndStopsOnSigterm)
UPDRAFT_CASE(TstFleetServerBin, refusesBadCommandLines)
