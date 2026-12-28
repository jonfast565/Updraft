#include "updraft/ui/RestartNotice.h"

#include "updraft/ui/Moments.h"

#include <algorithm>

namespace updraft::ui
{

using Phase = client::RestartPlan::Phase;

QDateTime RestartNotice::local(base::TimePoint t)
{
    return QDateTime::fromSecsSinceEpoch(
        std::chrono::duration_cast<std::chrono::seconds>(t.time_since_epoch()).count());
}

RestartNotice::RestartNotice(const client::RestartPlan& plan, QObject* parent)
    : Notice(parent)
{
    setPlan(plan);
    make("RestartNoticeView", "notice");
    connect(&m_timer, &QTimer::timeout, this, &RestartNotice::changed);
    m_timer.start(1000);
}

void RestartNotice::setPlan(const client::RestartPlan& plan)
{
    m_plan = plan;

    const bool going = plan.phase == Phase::Restarting;
    QStringList lines;

    if (!going)
    {
        lines << tr("Save your work.");
    }

    if (!plan.by.empty())
    {
        lines << tr("Asked by %1.").arg(QString::fromStdString(plan.by));
    }

    if (!going && !plan.postpone)
    {
        lines << tr("It can't be put off any longer.");
    }

    m_details = lines.join(u' ');
    emit changed();
}

void RestartNotice::setProblem(const QString& text)
{
    m_details = text;
    emit changed();
}

QString RestartNotice::headline() const
{
    return m_plan.phase == Phase::Restarting ? tr("This computer is restarting.")
                                             : tr("This computer restarts %1.").arg(Moments::ahead(local(m_plan.at)));
}

QString RestartNotice::latest() const
{
    return Moments::ahead(local(m_plan.latest));
}

bool RestartNotice::canHour() const
{
    const QDateTime hour = QDateTime::currentDateTime().addSecs(3600);

    return m_plan.postpone && hour > local(m_plan.at) && hour < local(m_plan.latest);
}

QString RestartNotice::countdown() const
{
    const qint64 secs = QDateTime::currentDateTime().secsTo(local(m_plan.at));

    if (m_plan.phase != Phase::Warning || secs <= 0)
    {
        return {};
    }

    return secs < 60    ? tr("less than a minute left")
           : secs < 120 ? tr("1 minute left")
                        : tr("%1 minutes left").arg(secs / 60);
}

// Rounded up: the agent holds it to the owner's limit.
void RestartNotice::postponeLatest()
{
    const qint64 secs = QDateTime::currentDateTime().secsTo(local(m_plan.latest));

    emit postponeRequested(int(std::clamp<qint64>(secs / 60 + 1, 1, 7 * 24 * 60)));
}

void RestartNotice::close()
{
    window()->hide();
    emit closed();
}

} // namespace updraft::ui
