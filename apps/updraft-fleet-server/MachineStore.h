#pragma once
#include "updraft/fleet/ComplianceRule.h"
#include "updraft/fleet/RuleEngine.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QString>

// Per-machine inventory for the fleet console: telemetry entries from agents that opted in (report.telemetry), the
// compliance rules admins edit, and the views built from them. It works on the connection FleetServer opened and reads
// the machine_state snapshots FleetServer already stores.
//
// A telemetry entry (inside POST /v1/report "reports"):
//   {"type":"telemetry", machine, platform, agent, host_groups?, label?, hostname?, check_interval_minutes?,
//    facts:{"disk.free_gb":41.5, "agent.uptime_s":86400, "os.version":"macOS 27.2", ...}}   (facts: at most 60 scalars)
// label and hostname are only present when the agent has report.identify on.
class MachineStore {
public:
    static constexpr int kMaxFacts = 60;
    static constexpr int kMaxRules = 200;
    static constexpr int kHistoryPerMetric = 500;
    static constexpr int kDefaultIntervalMinutes = 240;

    explicit MachineStore(QString connection) : m_conn(std::move(connection)) {}

    bool createTables(QString *err) const;
    bool storeTelemetry(const QJsonObject &entry, const QString &now) const;

    QJsonObject machines(const QDateTime &now) const;                          // {"machines":[...]}
    QJsonObject machine(const QString &id, const QDateTime &now) const;        // {} when unknown
    QJsonObject history(const QString &id, const QString &metric) const;       // {"metric", "points":[{ts,value}]}

    QJsonObject rules() const;                                                  // {"rules":[...]}
    bool setRules(const QJsonArray &rules, QString *why) const;                 // replaces all, or changes nothing
    QJsonObject compliance(const QDateTime &now) const;                         // {"rules":[{id,title,pass,fail,unknown,failing:[...]}], "machines":N}

private:
    struct Row;
    QList<Row> loadRows() const;
    QList<updraft::fleet::ComplianceRule> loadRules() const;
    QSqlDatabase db() const { return QSqlDatabase::database(m_conn); }
    QJsonObject toJson(const Row &r, const QDateTime &now, const QList<updraft::fleet::ComplianceRule> &rules, bool detail) const;

    QString m_conn;
};
