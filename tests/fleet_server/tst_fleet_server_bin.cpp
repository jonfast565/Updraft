// The real updraft-fleet-server executable: its command line, the "listening on" line, a request, a clean SIGTERM.
#include <QProcess>
#include <QTcpSocket>
#include "Test.h"
#include <QtCore>

#include <csignal>

class TstFleetServerBin : public QObject {
    static QByteArray get(quint16 port, const QByteArray &path, const QByteArray &token = {})
    {
        QTcpSocket s;
        s.connectToHost(QStringLiteral("127.0.0.1"), port);
        if (!s.waitForConnected(5000)) return {};
        s.write("GET " + path + " HTTP/1.1\r\n" + (token.isEmpty() ? QByteArray() : "Authorization: Bearer " + token + "\r\n") + "\r\n");
        QByteArray answer;
        while (s.waitForReadyRead(5000)) answer += s.readAll();
        return answer;
    }

public:
    void servesAndStopsOnSigterm()
    {
        QProcess p;
        p.start(QStringLiteral(FLEET_SERVER_BIN), {"--port", "0", "--admin-token", "ADMIN", "--report-token=AGENTS"});
        REQUIRE(p.waitForStarted());
        UPDRAFT_TRY(p.canReadLine(), 10000);
        const QByteArray line = p.readLine().trimmed();
        REQUIRE_MESSAGE(line.startsWith("listening on http://127.0.0.1:"), line.constData());
        const quint16 port = quint16(line.mid(line.lastIndexOf(':') + 1).toUInt());
        REQUIRE(port > 0);
        REQUIRE(get(port, "/health").startsWith("HTTP/1.1 200"));
        REQUIRE(get(port, "/admin/fleet", "ADMIN").startsWith("HTTP/1.1 200"));
        REQUIRE(get(port, "/admin/fleet", "nope").startsWith("HTTP/1.1 401"));
        ::kill(pid_t(p.processId()), SIGTERM);
        REQUIRE(p.waitForFinished(10000));
        UPDRAFT_COMPARE(p.exitStatus(), QProcess::NormalExit);
        UPDRAFT_COMPARE(p.exitCode(), 0);
    }

    void refusesBadCommandLines()
    {
        const QList<QStringList> bad = {{"--port", "70000"}, {"--port", "x"}, {"--nope"}, {"--port"}, {"stray"},
                                        {"--port", "1", "--port", "2"}, {"--tls", "c.pem"}};
        for (const QStringList &args : bad) {
            QProcess p;
            p.start(QStringLiteral(FLEET_SERVER_BIN), args);
            REQUIRE(p.waitForFinished(10000));
            UPDRAFT_COMPARE(p.exitCode(), 2);
            REQUIRE_MESSAGE(p.readAllStandardError().startsWith("error: "), qPrintable(args.join(' ')));
        }
        QProcess help;
        help.start(QStringLiteral(FLEET_SERVER_BIN), {"--help"});
        REQUIRE(help.waitForFinished(10000));
        UPDRAFT_COMPARE(help.exitCode(), 0);
        REQUIRE(help.readAllStandardOutput().contains("--report-token <token>"));
    }
};

UPDRAFT_CASE(TstFleetServerBin, servesAndStopsOnSigterm)
UPDRAFT_CASE(TstFleetServerBin, refusesBadCommandLines)
