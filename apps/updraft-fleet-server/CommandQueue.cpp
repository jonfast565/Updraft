#include "CommandQueue.h"

#include "updraft/db/QtDb.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/core/QtText.h"
#include "updraft/core/QtTime.h"

#include <QJsonDocument>
#include <QRegularExpression>

using updraft::fleet::Command;
using updraft::fleet::CommandCodec;
using updraft::QtDb;

namespace {

struct Opened { Command command; };

// The server cannot verify signatures (it holds no publisher key): it only checks the shape, so it can index and route.
std::optional<Opened> open(const QByteArray &envelope, QString *why)
{
    const std::string_view bytes = updraft::QtBytes::view(envelope);
    const auto doc = bytes.size() > CommandCodec::kMaxPayloadBytes * 2 ? std::nullopt : updraft::base::Json::parse(bytes);
    const auto payload = doc && doc->isObject() ? updraft::base::Crypto::fromBase64Up((*doc)["payload"].asString(), CommandCodec::kMaxPayloadBytes) : std::nullopt;
    if (!payload || (*doc)["signature"].asString().empty()) {
        *why = QStringLiteral("expected a signed command envelope");
        return std::nullopt;
    }
    std::string err;
    const auto cmd = CommandCodec::decode(*payload, &err);
    if (!cmd) {
        *why = QString::fromStdString(err);
        return std::nullopt;
    }
    return Opened{*cmd};
}

} // namespace

bool CommandQueue::createTables(QString *err) const
{
    const bool ok =
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS commands (
            id TEXT PRIMARY KEY, serial INTEGER NOT NULL, received TEXT NOT NULL, expires TEXT NOT NULL, action TEXT NOT NULL,
            product TEXT, version TEXT, envelope TEXT NOT NULL, targets TEXT NOT NULL))") &&
        m_db.execute("CREATE UNIQUE INDEX IF NOT EXISTS idx_commands_serial ON commands(serial)") &&
        m_db.execute(R"(CREATE TABLE IF NOT EXISTS command_results (
            command TEXT NOT NULL, machine TEXT NOT NULL, received TEXT NOT NULL, outcome TEXT NOT NULL, code TEXT,
            PRIMARY KEY (command, machine)))");
    if (!ok && err) *err = QString::fromStdString(m_db.lastError());
    return ok;
}

QString CommandQueue::enqueue(const QByteArray &envelope, const QDateTime &now, QString *id) const
{
    QString why;
    const auto o = open(envelope, &why);
    if (!o) return why;
    if (o->command.expires <= updraft::QtTime::toStd(now)) return QStringLiteral("command already expired");
    const auto count = m_db.scalar("SELECT COUNT(*) FROM commands");
    if (count && std::holds_alternative<std::int64_t>(*count) && std::get<std::int64_t>(*count) >= kMaxStored)
        return QStringLiteral("too many stored commands; wait for some to expire");
    const Command &c = o->command;
    const QJsonObject targets{{"all", c.allMachines}, {"machines", QJsonArray::fromStringList(updraft::QtText::fromStd(c.machines))}, {"host_groups", QJsonArray::fromStringList(updraft::QtText::fromStd(c.hostGroups))}};
    const bool stored = m_db.execute("INSERT INTO commands(id, serial, received, expires, action, product, version, envelope, targets) VALUES (?,?,?,?,?,?,?,?,?)",
                                     {QtDb::text(QString::fromStdString(c.id)), QtDb::num(c.serial), QtDb::text(now.toUTC().toString(Qt::ISODate)),
                                      QtDb::text(QString::fromStdString(updraft::base::Time::toIso(c.expires))),
                                      QtDb::text(QString::fromStdString(CommandCodec::actionName(c.action))), QtDb::text(QString::fromStdString(c.product)),
                                      QtDb::text(QString::fromStdString(c.version)), QtDb::text(QString::fromUtf8(envelope)),
                                      QtDb::text(QString::fromUtf8(QJsonDocument(targets).toJson(QJsonDocument::Compact)))});
    if (!stored) return QStringLiteral("a command with this id or serial already exists");
    *id = QString::fromStdString(c.id);
    return {};
}

QJsonArray CommandQueue::deliverable(const QString &machine, const QStringList &groups, qint64 after, const QDateTime &now) const
{
    QJsonArray out;
    const auto rows = m_db.query("SELECT envelope FROM commands WHERE serial > ? AND expires > ? ORDER BY serial",
                                 {QtDb::num(after), QtDb::text(now.toUTC().toString(Qt::ISODate))});
    if (!rows) return out;
    for (const updraft::db::Row &row : *rows) {
        if (out.size() >= kMaxPerDelivery) break;
        const QByteArray envelope = QtDb::str(row, 0).toUtf8();
        QString why;
        const auto o = open(envelope, &why);
        if (o && o->command.targets(machine.toStdString(), updraft::QtText::toStd(groups))) out.append(QJsonDocument::fromJson(envelope).object());
    }
    return out;
}

bool CommandQueue::storeResult(const QJsonObject &o, const QString &now) const
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{8,64}$")), idRe(QStringLiteral("^[A-Za-z0-9._-]{1,64}$")), codeRe(QStringLiteral("^[a-z-]{0,24}$"));
    static const QStringList kOutcomes = {"applied", "refused", "failed"};
    const QString machine = o.value(u"machine").toString(), command = o.value(u"command").toString(), outcome = o.value(u"outcome").toString(), code = o.value(u"code").toString();
    if (!hex.match(machine).hasMatch() || !idRe.match(command).hasMatch() || !kOutcomes.contains(outcome) || !codeRe.match(code).hasMatch()) return false;
    return m_db.execute("INSERT INTO command_results(command, machine, received, outcome, code) VALUES (?,?,?,?,?) "
                        "ON CONFLICT(command, machine) DO UPDATE SET received = excluded.received, outcome = excluded.outcome, code = excluded.code",
                        {QtDb::text(command), QtDb::text(machine), QtDb::text(now), QtDb::text(outcome), QtDb::text(code)});
}

QJsonObject CommandQueue::list(const QDateTime &now) const
{
    QJsonArray out;
    const auto rows = m_db.query("SELECT id, serial, received, expires, action, product, version, targets FROM commands ORDER BY serial DESC LIMIT 100");
    if (!rows) return {{"commands", out}};
    for (const updraft::db::Row &q : *rows) {
        const QString id = QtDb::str(q, 0);
        QJsonObject o{{"id", id}, {"serial", qint64(q.integer(1))}, {"received", QtDb::str(q, 2)}, {"expires", QtDb::str(q, 3)},
                      {"expired", QDateTime::fromString(QtDb::str(q, 3), Qt::ISODate) <= now}, {"action", QtDb::str(q, 4)},
                      {"product", QtDb::str(q, 5)}, {"version", QtDb::str(q, 6)},
                      {"targets", QJsonDocument::fromJson(QtDb::str(q, 7).toUtf8()).object()}};
        for (const char *k : {"applied", "refused", "failed"}) o[QLatin1String(k)] = 0;
        const auto counts = m_db.query("SELECT outcome, COUNT(*) FROM command_results WHERE command = ? GROUP BY outcome", {QtDb::text(id)});
        if (counts)
            for (const updraft::db::Row &r : *counts) o[QtDb::str(r, 0)] = int(r.integer(1));
        out.append(o);
    }
    return {{"commands", out}};
}
