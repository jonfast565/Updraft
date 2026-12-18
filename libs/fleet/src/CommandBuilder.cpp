#include "updraft/fleet/CommandBuilder.h"
#include "updraft/core/Version.h"

#include <QJsonObject>
#include <QRandomGenerator>
#include <algorithm>

namespace updraft::fleet {

BuiltCommand CommandBuilder::build(CommandAction action, const QString &product, const QString &version, const CommandTarget &target,
                                   bool overrideWindow, const QDateTime &now, qint64 lastSerial, int validForMinutes, const QString &acceptLicense)
{
    Command c;
    c.action = action;
    if (needsProduct(action)) {
        if (product.trimmed().isEmpty()) return {std::nullopt, QStringLiteral("Choose a product.")};
        c.product = product.trimmed();
    }
    if (action == CommandAction::Install) {
        const auto v = Version::parse(version.trimmed());
        if (!v) return {std::nullopt, QStringLiteral("Enter a version such as 2.1.0.")};
        c.version = v->toString();
        c.overrideWindow = overrideWindow;
        c.acceptLicense = acceptLicense.trimmed();
    }
    if (target.isEmpty()) return {std::nullopt, QStringLiteral("Choose who should receive it.")};
    if (validForMinutes < 1 || validForMinutes > 30 * 24 * 60) return {std::nullopt, QStringLiteral("A command must be valid for between a minute and 30 days.")};
    c.allMachines = target.all;
    if (!target.all) { c.machines = target.machines; c.hostGroups = target.groups; }
    c.id = QStringLiteral("cmd-%1").arg(QRandomGenerator::system()->generate64(), 16, 16, QLatin1Char('0'));
    c.serial = std::max<qint64>(lastSerial + 1, now.toSecsSinceEpoch());
    c.issued = now.toUTC().addSecs(-30);   // a little in the past: agents refuse commands dated in the future
    c.expires = now.toUTC().addSecs(qint64(validForMinutes) * 60);
    QString why;
    const QByteArray wire = CommandCodec::encode(c);
    if (wire.size() > CommandCodec::kMaxPayloadBytes)
        return {std::nullopt, QStringLiteral("That is too many machines to name one by one. Pick host groups, or everyone.")};
    if (!CommandCodec::decode(wire, &why)) return {std::nullopt, why};
    return {c, {}};
}

qint64 CommandBuilder::highestSerial(const QJsonArray &commands)
{
    qint64 best = 0;
    for (const QJsonValue &v : commands) best = std::max<qint64>(best, v.toObject().value(u"serial").toInteger());
    return best;
}

} // namespace updraft::fleet
