#include "updraft/fleet_ui/ExceptionForm.h"

#include "updraft/fleet/RuleException.h"
#include "updraft/fleet_forms/RuleForm.h"

#include <QDateTime>

namespace updraft::fleet_ui
{

QString ExceptionForm::daysAhead(int days)
{
    return QDateTime::currentDateTimeUtc().date().addDays(days).toString(Qt::ISODate);
}

void ExceptionForm::begin(const QString& rule, const QStringList& names, Save save)
{
    m_rule = rule;
    m_names = names;
    m_save = std::move(save);
    m_reason.clear();
    m_until = daysAhead(30);
    emit changed();
    emit asked();
}

QString ExceptionForm::whom() const
{
    if (m_names.size() <= 3)
    {
        return m_names.join(QStringLiteral(", "));
    }

    return tr("%1 machines: %2 and %3 more")
        .arg(m_names.size())
        .arg(m_names.mid(0, 2).join(QStringLiteral(", ")))
        .arg(m_names.size() - 2);
}

void ExceptionForm::setReason(const QString& r)
{
    m_reason = r;
    emit changed();
}

void ExceptionForm::setUntil(const QString& u)
{
    m_until = u.trimmed();
    emit changed();
}

QString ExceptionForm::judge(const QString& reason, const QString& until)
{
    fleet::RuleException exception;
    std::string why;
    const base::Json body = base::Json().set("reason", reason.toStdString()).set("until", until.toStdString());

    return fleet::RuleException::read(body, base::Time::now(), &exception, &why) ? QString() : RuleForm::said(why);
}

QString ExceptionForm::reasonProblem() const
{
    return m_reason.trimmed().isEmpty() ? QString() : judge(m_reason.trimmed(), daysAhead(1));
}

QString ExceptionForm::untilProblem() const
{
    return judge(QStringLiteral("x"), m_until);
}

QString ExceptionForm::whyNot() const
{
    if (m_reason.trimmed().isEmpty())
    {
        return tr("Say why.");
    }

    return judge(m_reason.trimmed(), m_until);
}

QJsonObject ExceptionForm::body() const
{
    return { { "reason", m_reason.trimmed() }, { "until", m_until } };
}

void ExceptionForm::save()
{
    if (!m_save || !whyNot().isEmpty())
    {
        return;
    }

    m_save(body());
    emit finished();
}

} // namespace updraft::fleet_ui
