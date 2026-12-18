#include "updraft/fleet/Command.h"
#include "updraft/core/Version.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>

namespace updraft::fleet {

namespace {

struct ActionName { CommandAction a; const char *name; };
const ActionName kActions[] = {
    {CommandAction::CheckNow, "check-now"}, {CommandAction::Pause, "pause"}, {CommandAction::Resume, "resume"},
    {CommandAction::Install, "install"}, {CommandAction::Rollback, "rollback"},
};

bool reject(QString *why, const QString &msg) { if (why) *why = msg; return false; }

bool readList(const QJsonObject &o, const char *key, const QRegularExpression &re, int maxCount, QStringList *out, QString *why)
{
    const QJsonValue v = o.value(QLatin1String(key));
    if (v.isUndefined()) return true;
    if (!v.isArray() || v.toArray().size() > maxCount) return reject(why, QStringLiteral("%1 must be a short list").arg(key));
    for (const QJsonValue &e : v.toArray()) {
        if (!e.isString() || !re.match(e.toString()).hasMatch()) return reject(why, QStringLiteral("invalid entry in %1").arg(key));
        *out << e.toString();
    }
    return true;
}

bool readTimes(const QJsonObject &o, Command *c, QString *why)
{
    c->issued = QDateTime::fromString(o.value(u"issued").toString(), Qt::ISODate).toUTC();
    c->expires = QDateTime::fromString(o.value(u"expires").toString(), Qt::ISODate).toUTC();
    if (!c->issued.isValid() || !c->expires.isValid()) return reject(why, QStringLiteral("issued and expires must be ISO dates"));
    if (c->expires <= c->issued) return reject(why, QStringLiteral("expires must be after issued"));
    return true;
}

bool readTargets(const QJsonObject &o, Command *c, QString *why)
{
    static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{8,64}$"));
    static const QRegularExpression group(QStringLiteral("^[A-Za-z0-9._-]{1,40}$"));
    c->allMachines = o.value(u"all").toBool(false);
    if (!readList(o, "machines", hex, 1000, &c->machines, why)) return false;
    if (!readList(o, "host_groups", group, 20, &c->hostGroups, why)) return false;
    const bool any = c->allMachines || !c->machines.isEmpty() || !c->hostGroups.isEmpty();
    return any || reject(why, QStringLiteral("a command needs targets (all, machines or host_groups)"));
}

bool readAction(const QJsonObject &o, Command *c, QString *why)
{
    static const QRegularExpression product(QStringLiteral("^[A-Za-z0-9._-]{1,100}$"));
    const auto a = CommandCodec::actionFromName(o.value(u"action").toString());
    if (!a) return reject(why, QStringLiteral("unknown action"));
    c->action = *a;
    c->product = o.value(u"product").toString();
    c->version = o.value(u"version").toString();
    c->overrideWindow = o.value(u"override_window").toBool(false);
    if (o.contains(u"accept_license")) {
        c->acceptLicense = o.value(u"accept_license").toString();
        static const QRegularExpression name(QStringLiteral("^[^\\x00-\\x1f]{1,120}$"));
        if (!o.value(u"accept_license").isString() || !name.match(c->acceptLicense).hasMatch()) return reject(why, QStringLiteral("accept_license must be one line of at most 120 characters"));
        if (*a != CommandAction::Install) return reject(why, QStringLiteral("accept_license belongs to install"));
    }
    const bool needsProduct = *a == CommandAction::Install || *a == CommandAction::Rollback;
    if (needsProduct && !product.match(c->product).hasMatch()) return reject(why, QStringLiteral("install and rollback need a product"));
    if (*a == CommandAction::Install && !Version::parse(c->version)) return reject(why, QStringLiteral("install needs a semantic version"));
    return true;
}

} // namespace

bool Command::targets(const QString &machineId, const QStringList &groups) const
{
    if (allMachines || machines.contains(machineId)) return true;
    for (const QString &g : hostGroups) if (groups.contains(g)) return true;
    return false;
}

QString CommandCodec::actionName(CommandAction a)
{
    for (const ActionName &x : kActions) if (x.a == a) return QString::fromLatin1(x.name);
    return {};
}

std::optional<CommandAction> CommandCodec::actionFromName(const QString &name)
{
    for (const ActionName &x : kActions) if (name == QLatin1String(x.name)) return x.a;
    return std::nullopt;
}

QByteArray CommandCodec::encode(const Command &c)
{
    QJsonObject o{{"v", 1}, {"id", c.id}, {"serial", double(c.serial)},
                  {"issued", c.issued.toUTC().toString(Qt::ISODate)}, {"expires", c.expires.toUTC().toString(Qt::ISODate)},
                  {"action", actionName(c.action)}};
    if (!c.product.isEmpty()) o["product"] = c.product;
    if (!c.version.isEmpty()) o["version"] = c.version;
    if (c.overrideWindow) o["override_window"] = true;
    if (!c.acceptLicense.isEmpty()) o["accept_license"] = c.acceptLicense;
    if (c.allMachines) o["all"] = true;
    if (!c.machines.isEmpty()) o["machines"] = QJsonArray::fromStringList(c.machines);
    if (!c.hostGroups.isEmpty()) o["host_groups"] = QJsonArray::fromStringList(c.hostGroups);
    return QJsonDocument(o).toJson(QJsonDocument::Compact);
}

std::optional<Command> CommandCodec::decode(const QByteArray &json, QString *why)
{
    static const QRegularExpression idRe(QStringLiteral("^[A-Za-z0-9._-]{1,64}$"));
    if (json.size() > kMaxPayloadBytes) { reject(why, QStringLiteral("command too large")); return std::nullopt; }
    QJsonParseError err;
    const QJsonDocument doc = QJsonDocument::fromJson(json, &err);
    if (err.error != QJsonParseError::NoError || !doc.isObject()) { reject(why, QStringLiteral("command is not a JSON object")); return std::nullopt; }
    const QJsonObject o = doc.object();
    Command c;
    c.id = o.value(u"id").toString();
    const double serial = o.value(u"serial").toDouble(-1);
    if (o.value(u"v").toInt() != 1) { reject(why, QStringLiteral("unsupported command version")); return std::nullopt; }
    if (!idRe.match(c.id).hasMatch()) { reject(why, QStringLiteral("invalid command id")); return std::nullopt; }
    if (serial < 1 || serial > 9007199254740992.0) { reject(why, QStringLiteral("invalid serial")); return std::nullopt; }
    c.serial = qint64(serial);
    if (!readTimes(o, &c, why) || !readAction(o, &c, why) || !readTargets(o, &c, why)) return std::nullopt;
    return c;
}

} // namespace updraft::fleet
