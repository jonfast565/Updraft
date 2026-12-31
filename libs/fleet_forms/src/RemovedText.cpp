#include "updraft/fleet_forms/RemovedText.h"

#include "updraft/fleet/Removed.h"
#include "updraft/qt_convert/QtJson.h"

#include <QLocale>

namespace updraft::fleet_ui
{

QString RemovedText::note(const QJsonObject& answer, const QString& what)
{
    const auto removed = fleet::Removed::fromJson(QtJson::fromQt(answer.value(u"removed")));

    return removed ? QStringLiteral("%1 was %2.").arg(what, QString::fromStdString(removed->text())) : QString();
}

QString RemovedText::size(const QJsonObject& entry)
{
    const qint64 bytes = entry.value(u"output_bytes").toInteger();

    if (bytes == 0 && entry.contains(u"output_removed"))
    {
        return QStringLiteral("Removed");
    }

    return QLocale().formattedDataSize(bytes);
}

QString RemovedText::kept(const QJsonObject& answer, const QString& what)
{
    const qint64 days = answer.value(u"kept_days").toInteger();

    return days > 0 ? QStringLiteral("%1 are removed after %2.")
                          .arg(what, QString::fromStdString(fleet::Removed::days(days)))
                    : QString();
}

} // namespace updraft::fleet_ui
