#include "CommandQueue.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

using updraft::fleet::Command;
using updraft::fleet::CommandCodec;

namespace {

struct Opened { QByteArray payload; Command command; };

std::optional<Opened> open(const QByteArray &envelope, QString *why)
{
    const QJsonDocument doc = QJsonDocument::fromJson(envelope);
    const auto payload = QByteArray::fromBase64Encoding(doc.object().value(u"payload").toString().toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
    if (envelope.size() > CommandCodec::kMaxPayloadBytes * 2 || !doc.isObject() || !payload || doc.object().value(u"signature").toString().isEmpty()) {
        *why = QStringLiteral("expected a signed command envelope");
        return std::nullopt;
    }
    const auto cmd = CommandCodec::decode(payload.decoded, why);
    if (!cmd) return std::nullopt;
    return Opened{payload.decoded, *cmd};
}

} // namespace

bool CommandQueue::createTables(QString *err) const
{
    QSqlQuery q(db());
    const bool ok =
        q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS commands (
            id TEXT PRIMARY KEY, serial INTEGER NOT NULL, received TEXT NOT NULL, expires TEXT NOT NULL, action TEXT NOT NULL,
            product TEXT, version TEXT, envelope TEXT NOT NULL, targets TEXT NOT NULL))")) &&
        q.exec(QStringLiteral("CREATE UNIQUE INDEX IF NOT EXISTS idx_commands_serial ON commands(serial)")) &&
        q.exec(QStringLiteral(R"(CREATE TABLE IF NOT EXISTS command_results (
            command TEXT NOT NULL, machine TEXT NOT NULL, received TEXT NOT NULL, outcome TEXT NOT NULL, code TEXT,
            PRIMARY KEY (command, machine)))"));
    if (!ok && err) *err = q.lastError().text();
    return ok;
}

QString CommandQueue::enqueue(const QByteArray &envelope, const QDateTime &now, QString *id) const
{
    QString why;
    const auto o = open(envelope, &why);
    if (!o) return why;
    if (o->command.expires <= now) return QStringLiteral("command already expired");
    QSqlQuery count(db());
    count.exec(QStringLiteral("SELECT COUNT(*) FROM commands"));
    if (count.next() && count.value(0).toInt() >= kMaxStored) return QStringLiteral("too many stored commands; wait for some to expire");
    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT INTO commands(id, serial, received, expires, action, product, version, envelope, targets) VALUES (?,?,?,?,?,?,?,?,?)"));
    const Command &c = o->command;
    const QJsonObject targets{{"all", c.allMachines}, {"machines", QJsonArray::fromStringList(c.machines)}, {"host_groups", QJsonArray::fromStringList(c.hostGroups)}};
    for (const QVariant &v : QVariantList{c.id, c.serial, now.toUTC().toString(Qt::ISODate), c.expires.toString(Qt::ISODate), CommandCodec::actionName(c.action), c.product, c.version,
                                          QString::fromUtf8(envelope), QString::fromUtf8(QJsonDocument(targets).toJson(QJsonDocument::Compact))})
        q.addBindValue(v);
    if (!q.exec()) return QStringLiteral("a command with this id or serial already exists");
    *id = c.id;
    return {};
}

QJsonArray CommandQueue::deliverable(const QString &machine, const QStringList &groups, qint64 after, const QDateTime &now) const
{
    QSqlQuery q(db());
    q.prepare(QStringLiteral("SELECT envelope FROM commands WHERE serial > ? AND expires > ? ORDER BY serial"));
    q.addBindValue(after);
    q.addBindValue(now.toUTC().toString(Qt::ISODate));
    q.exec();
    QJsonArray out;
    while (q.next() && out.size() < kMaxPerDelivery) {
        const QByteArray envelope = q.value(0).toString().toUtf8();
        QString why;
        const auto o = open(envelope, &why);
        if (o && o->command.targets(machine, groups)) out.append(QJsonDocument::fromJson(envelope).object());
    }
    return out;
}

bool CommandQueue::storeResult(const QJsonObject &o, const QString &now) const
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{8,64}$")), idRe(QStringLiteral("^[A-Za-z0-9._-]{1,64}$")), codeRe(QStringLiteral("^[a-z-]{0,24}$"));
    static const QStringList kOutcomes = {"applied", "refused", "failed"};
    const QString machine = o.value(u"machine").toString(), command = o.value(u"command").toString(), outcome = o.value(u"outcome").toString(), code = o.value(u"code").toString();
    if (!hex.match(machine).hasMatch() || !idRe.match(command).hasMatch() || !kOutcomes.contains(outcome) || !codeRe.match(code).hasMatch()) return false;
    QSqlQuery q(db());
    q.prepare(QStringLiteral("INSERT OR REPLACE INTO command_results(command, machine, received, outcome, code) VALUES (?,?,?,?,?)"));
    for (const QVariant &v : QVariantList{command, machine, now, outcome, code}) q.addBindValue(v);
    return q.exec();
}

QJsonObject CommandQueue::list(const QDateTime &now) const
{
    QSqlQuery q(db());
    q.exec(QStringLiteral("SELECT id, serial, received, expires, action, product, version, targets FROM commands ORDER BY serial DESC LIMIT 100"));
    QJsonArray out;
    while (q.next()) {
        const QString id = q.value(0).toString();
        QJsonObject o{{"id", id}, {"serial", q.value(1).toLongLong()}, {"received", q.value(2).toString()}, {"expires", q.value(3).toString()},
                      {"expired", QDateTime::fromString(q.value(3).toString(), Qt::ISODate) <= now}, {"action", q.value(4).toString()},
                      {"product", q.value(5).toString()}, {"version", q.value(6).toString()},
                      {"targets", QJsonDocument::fromJson(q.value(7).toString().toUtf8()).object()}};
        QSqlQuery r(db());
        r.prepare(QStringLiteral("SELECT outcome, COUNT(*) FROM command_results WHERE command = ? GROUP BY outcome"));
        r.addBindValue(id);
        r.exec();
        for (const char *k : {"applied", "refused", "failed"}) o[QLatin1String(k)] = 0;
        while (r.next()) o[r.value(0).toString()] = r.value(1).toInt();
        out.append(o);
    }
    return {{"commands", out}};
}
