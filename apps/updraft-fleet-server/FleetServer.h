#pragma once
#include "CommandQueue.h"
#include "MachineStore.h"
#include "updraft/httpserver/HttpServer.h"

#include <QJsonObject>
#include <QObject>
#include "updraft/db/Database.h"

#include <QRegularExpression>

#include <memory>

// Collects fleet reports from agents and summarises them for admins.
//
//   POST /v1/report     {"reports":[{machine, platform, agent, product, from, version, channel, kind, automatic,
//                        outcome, error_code?, rollback, ts}, ...]}    (Authorization: Bearer <report token>, if set)
//                       -> {"ok":true,"accepted":N}. At most 100 reports per request; malformed ones are skipped.
//                       A {"type":"state", machine, platform, agent, host_groups?, products:[{product, installed, channel,
//                       install_mode, ready?, ready_reason?, install_at?}]} entry is a snapshot of one machine: it replaces
//                       that machine's previous one (what is installed now, and what is downloaded and waiting for when).
//   GET  /admin/fleet?product=P&channel=C&stale_days=N                  (Authorization: Bearer <admin token>)
//                       -> {"products":[{product, machines, versions[], outcomes{}, failures[], rollbacks, stale[], newest{},
//                          ready[{version, reason, machines}], scheduled[{install_at, machines}]}]}
//   Console API (admin token): GET /admin/machines, GET /admin/machines/<id>[?history=<metric>], GET|PUT /admin/rules
//                       ({"rules":[...]} replaces all or none), GET /admin/compliance. See MachineStore.h for telemetry entries.
//   Signed commands (relay only, see CommandQueue.h): POST|GET /admin/commands; /v1/report may carry machine, host_groups and
//                       after, and then answers with the commands addressed to that machine.
//   GET  /health
//
// Storage is a database (--db-url sqlite:///file or postgres://...), or one SQLite file (--data); without either the
// server keeps everything in memory.
class FleetServer : public QObject {
    Q_OBJECT
public:
    struct Options {
        updraft::http::HttpServer::Options http;
        QString dataFile;      // "" = in memory (ignored when dbUrl is set)
        QString dbUrl;         // "sqlite:///path" or "postgres://..."; "" = use dataFile
        QString reportToken;   // "" = anyone who can reach the server may report
        QString adminToken;    // "" = no admin API
        bool keepBodies = false;   // tests: keep every accepted POST body in receivedBodies
    };
    QList<QByteArray> receivedBodies;
    explicit FleetServer(Options o, QObject *parent = nullptr);
    ~FleetServer() override;
    bool start(QString *err);
    quint16 port() const { return m_http ? m_http->port() : 0; }
    QString scheme() const { return m_http ? m_http->scheme() : QStringLiteral("http"); }

    QJsonObject summary(const QString &product, const QString &channel, int staleDays) const;

private:
    void handle(const updraft::http::ResponderPtr &s, const updraft::http::Request &r);
    int store(const QJsonArray &reports);
    bool storeOne(const QJsonObject &o, const QString &now);
    bool storeEntry(const QJsonObject &o, const QString &now, const QRegularExpression &hex);
    bool storeState(const QJsonObject &state, const QString &now);
    bool handleAdmin(const updraft::http::ResponderPtr &s, const updraft::http::Request &r);
    bool handleCommands(const updraft::http::ResponderPtr &s, const updraft::http::Request &r);

    Options m_opt;
    std::unique_ptr<updraft::db::Database> m_db;
    std::unique_ptr<MachineStore> m_machines;
    std::unique_ptr<CommandQueue> m_commands;
    std::unique_ptr<updraft::http::HttpServer> m_http;
};
