#include "updraft/fleet_forms/Recent.h"

#include <QFileInfo>

namespace updraft::fleet_ui
{

QSettings* Recent::s_settings = nullptr;

QStringList Recent::list(const QString& kind)
{
    return s_settings ? s_settings->value("recent/" + kind).toStringList().mid(0, kKept) : QStringList();
}

void Recent::add(const QString& kind, const QString& value)
{
    if (!s_settings || value.isEmpty())
    {
        return;
    }

    QStringList values = list(kind);

    values.removeAll(value);
    values.prepend(value);
    s_settings->setValue("recent/" + kind, values.mid(0, kKept));
}

QStringList Recent::files(const QString& kind)
{
    QStringList out;

    for (const QString& f : list(kind))
    {
        if (QFileInfo(f).isFile())
        {
            out << f;
        }
    }

    return out;
}

} // namespace updraft::fleet_ui
