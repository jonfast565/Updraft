#include "updraft/ui_style/ComputerWords.h"

#include <QJsonArray>
#include <QStringList>

namespace updraft::ui_style
{

QList<QVariantMap> ComputerWords::rows(const QJsonObject& computer)
{
    static const struct
    {
        const char* key;
        const char* name;
    } shown[] =
    {
        { "name", QT_TR_NOOP("Name") },
        { "user", QT_TR_NOOP("Signed in") },
        { "system", QT_TR_NOOP("System") },
        { "maker", QT_TR_NOOP("Maker") },
        { "model", QT_TR_NOOP("Model") },
        { "serial", QT_TR_NOOP("Serial number") },
        { "processor", QT_TR_NOOP("Processor") },
        { "addresses", QT_TR_NOOP("IP address") },
        { "macs", QT_TR_NOOP("MAC address") }
    };

    QList<QVariantMap> out;

    for (const auto& [key, name] : shown)
    {
        const QJsonValue object = computer.value(QLatin1String(key));
        const QString value =
            object.isArray() ? object.toVariant().toStringList().join(QStringLiteral(", ")) : object.toString();

        if (value.isEmpty())
        {
            continue;
        }

        out << QVariantMap
        {
            {
                QStringLiteral("key"),
                QLatin1String(key)
            },
            {
                QStringLiteral("name"),
                tr(name)
            },
            {
                QStringLiteral("value"),
                value
            }
        };
    }

    return out;
}

QString ComputerWords::searched(const QJsonObject& computer)
{
    QStringList all{ computer.value(u"seen_from").toString() };

    for (const QVariantMap& row : rows(computer))
    {
        all << row.value(QStringLiteral("value")).toString();
    }

    return all.join(u'\n');
}

} // namespace updraft::ui_style
