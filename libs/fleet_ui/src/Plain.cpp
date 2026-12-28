#include "Plain.h"

#include "updraft/fleet_ui/MachineSettingsDesk.h"

#include <QPointer>

namespace updraft::fleet_ui
{

QString Plain::text(const std::string& s)
{
    QString out;

    const QString whole = q(s);
    for (const char32_t c : whole.toUcs4())
    {
        out +=
            hidden(c) ? QStringLiteral("⟨U+%1⟩").arg(uint(c), 4, 16, QChar(u'0')).toUpper() : QString::fromUcs4(&c, 1);
    }

    const bool bare = !out.isEmpty() && out == out.trimmed() && !looksOther(out);

    return bare ? out : u'“' + out + u'”';
}

QStringList Plain::lines(const base::Json& v, const QString& name)
{
    const auto named = [&](const QString& value)
    {
        return QStringList{ name.isEmpty() ? value : QStringLiteral("%1: %2").arg(name, value) };
    };

    if (v.isObject() && v.size() > 0)
    {
        QStringList out;

        for (const auto& [key, one] : v.object())
        {
            out += lines(one, name.isEmpty() ? text(key) : name + QStringLiteral(" › ") + text(key));
        }

        return out;
    }

    if (v.isArray() && v.size() > 0)
    {
        QStringList out;

        for (std::size_t i = 0; i < v.size(); ++i)
        {
            out +=
                lines(v[i], name.isEmpty() ? QString::number(i + 1) : QStringLiteral("%1 › %2").arg(name).arg(i + 1));
        }

        return out;
    }

    if (v.isString())
    {
        return named(text(v.asString()));
    }

    if (v.isBool())
    {
        return named(v.asBool() ? MachineSettingsDesk::tr("On") : MachineSettingsDesk::tr("Off"));
    }

    return named(v.isNumber() ? q(v.dump()) : MachineSettingsDesk::tr("nothing"));
}

bool Plain::hidden(char32_t c)
{
    if (c == U' ')
    {
        return false;
    }

    const auto kind = QChar::category(c);

    return kind == QChar::Other_Control || kind == QChar::Other_Format || kind == QChar::Other_PrivateUse ||
           kind == QChar::Other_NotAssigned || QChar::isSpace(c) || kind == QChar::Mark_NonSpacing ||
           kind == QChar::Mark_Enclosing;
}

} // namespace updraft::fleet_ui
