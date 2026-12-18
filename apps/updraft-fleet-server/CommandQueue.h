#pragma once
#include "updraft/fleet/Command.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include "updraft/db/Database.h"

#include <QString>

// The server's side of signed commands. It is a relay: it cannot sign, and it does not (cannot) check signatures,
// because it holds no publisher key. It only checks that an envelope is well formed, still valid and addressed to
// someone, so it can route it; agents verify the signature themselves.
//
//   POST /admin/commands   a CommandSigner envelope   -> {"ok":true,"id":...}
//   GET  /admin/commands                              -> {"commands":[{id, serial, action, product, version, expires,
//                                                         applied, refused, failed}]}
//   POST /v1/report  {"reports":[...], "machine":hex, "host_groups":[...], "after":N}
//                                                     -> {"commands":[envelope, ...]}  (serial > after, not expired, addressed to it)
//   a {"type":"command_result", machine, command, outcome: applied|refused|failed, code?} report entry feeds the counts.
class CommandQueue {
public:
    static constexpr int kMaxPerDelivery = 20;
    static constexpr int kMaxStored = 500;

    explicit CommandQueue(updraft::db::Database &db) : m_db(db) {}

    bool createTables(QString *err) const;
    // Empty on success (and *id set), otherwise the reason.
    QString enqueue(const QByteArray &envelope, const QDateTime &now, QString *id) const;
    QJsonArray deliverable(const QString &machine, const QStringList &groups, qint64 after, const QDateTime &now) const;
    bool storeResult(const QJsonObject &entry, const QString &now) const;
    QJsonObject list(const QDateTime &now) const;

private:
    updraft::db::Database &m_db;
};
