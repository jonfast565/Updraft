// updraft-fleet-server: collects the agents' fleet reports and answers `updraftctl fleet status`.
//
//   updraft-fleet-server --port 8444 --data fleet.sqlite --report-token AGENTS --admin-token ADMIN [--tls cert.pem --tls-key key.pem]
//
// The first line on stdout is "listening on <scheme>://<address>:<port>" (tests start it with --port 0 and read it).
#include "FleetServer.h"

#ifdef UPDRAFT_HAVE_POSTGRES
#include "updraft/db_postgres/PostgresDriver.h"
#endif

#include <QCommandLineParser>
#include <QCoreApplication>
#include <QTextStream>

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#ifdef UPDRAFT_HAVE_POSTGRES
    updraft::db::PostgresDriver::install();
#endif
    QCoreApplication::setApplicationName(QStringLiteral("updraft-fleet-server"));
    QCommandLineParser p;
    p.setApplicationDescription(QStringLiteral("Fleet report server for Updraft agents"));
    p.addHelpOption();
    const QCommandLineOption bindOpt("bind", "Address to listen on (default 127.0.0.1).", "address", "127.0.0.1");
    const QCommandLineOption portOpt("port", "Port (0 = any free port).", "port", "8444");
    const QCommandLineOption dataOpt("data", "SQLite file for the reports (default: in memory).", "file");
    const QCommandLineOption reportOpt("report-token", "Agents must send this bearer token (agent config report.token).", "token");
    const QCommandLineOption adminOpt("admin-token", "Enables /admin/fleet for requests with this bearer token.", "token");
    const QCommandLineOption tlsOpt("tls", "Serve HTTPS with this PEM certificate (and --tls-key).", "cert");
    const QCommandLineOption tlsKeyOpt("tls-key", "PEM private key for --tls.", "key");
    const QCommandLineOption dbOpt("db-url", "Database url: sqlite:///path/file.db or postgres://user:pw@host/db (overrides --data).", "url");
    p.addOptions({dbOpt, bindOpt, portOpt, dataOpt, reportOpt, adminOpt, tlsOpt, tlsKeyOpt});
    p.process(app);
    QTextStream out(stdout), err(stderr);
    FleetServer::Options o;
    o.http.bindAddress = p.value(bindOpt).toStdString();
    bool ok = false;
    const uint port = p.value(portOpt).toUInt(&ok);
    if (!ok || port > 65535) { err << "invalid --port\n"; return 2; }
    o.http.port = std::uint16_t(port);
    o.http.tlsCert = p.value(tlsOpt).toStdString();
    o.http.tlsKey = p.value(tlsKeyOpt).toStdString();
    o.http.maxRequest = 256 * 1024;
    o.dataFile = p.value(dataOpt).toStdString();
    o.dbUrl = p.value(dbOpt).toStdString();
    o.reportToken = p.value(reportOpt).toStdString();
    o.adminToken = p.value(adminOpt).toStdString();
    FleetServer server(o);
    std::string why;
    if (!server.start(&why)) { err << "error: " << QString::fromStdString(why) << "\n"; return 1; }
    out << "listening on " << QString::fromStdString(server.scheme()) << "://" << QString::fromStdString(o.http.bindAddress) << ':' << server.port() << Qt::endl;
    if (o.reportToken.empty()) err << "note: anyone who can reach this server may send reports (--report-token)\n";
    if (o.adminToken.empty()) err << "note: /admin/fleet is off (--admin-token)\n";
    err.flush();
    return app.exec();
}
