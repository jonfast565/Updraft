#include "updraft/setup_ui/RunProgress.h"

#include <algorithm>

namespace updraft::setup_ui
{

RunProgress::RunProgress(SetupRun* run, const QString& product, QObject* parent)
    : QObject(parent),
      m_run(run),
      m_product(product)
{
    m_tick.setInterval(1000);
    connect(&m_tick, &QTimer::timeout, this, &RunProgress::changed);
    connect(run, &SetupRun::changed, this, &RunProgress::begin);
    connect(run, &SetupRun::packages, this,
            [this](int count)
            {
                m_packages = count;
                refresh();
            });
    connect(run, &SetupRun::prerequisite, this,
            [this](const QString& what)
            {
                if (!m_prerequisite.isEmpty())
                {
                    m_done = std::min(m_done + 1, m_packages - 1);
                }

                m_prerequisite = what;
                refresh();
            });
    connect(run, &SetupRun::step, this,
            [this](int index, int count, const QString& what)
            {
                m_started = true;
                m_done = m_packages - 1;
                m_inStep = -1;
                m_op.op(index, count, what.toStdString());
                refresh();
            });
    connect(run, &SetupRun::stepProgress, this,
            [this](qint64 done, qint64 total, const QString& item)
            {
                m_op.step(done, total, item.toStdString());
                m_inStep = total > 0 ? int(100.0 * double(done) / double(total)) : -1;
                refresh();
            });
    connect(run, &SetupRun::ended, this,
            [this](bool ok)
            {
                if (ok)
                {
                    m_clock.update(1.0);
                }

                emit changed();
            });
}

void RunProgress::begin()
{
    if (m_run->running() && !m_tick.isActive())
    {
        m_clock.restart();
        m_tick.start();
    }

    if (!m_run->running())
    {
        m_tick.stop();
    }

    emit changed();
}

void RunProgress::refresh()
{
    m_clock.update((m_done + part()) / m_packages);
    emit changed();
}

QString RunProgress::package() const
{
    if (!several())
    {
        return {};
    }

    return QObject::tr("Package %1 of %2").arg(m_done + 1).arg(m_packages) + QStringLiteral(" · ") +
           (m_started || m_prerequisite.isEmpty() ? m_product : m_prerequisite);
}

QString RunProgress::status() const
{
    if (m_run->stopping())
    {
        return QObject::tr("Stopping and undoing the changes…");
    }

    return m_started ? QString::fromStdString(m_op.detail()) : m_prerequisite;
}

QString RunProgress::step() const
{
    if (!m_started)
    {
        return {};
    }

    QString s = QObject::tr("Step %1 of %2").arg(m_op.index() + 1).arg(m_op.count());

    if (!m_op.item().empty())
    {
        s += QStringLiteral(" · ") + QString::fromStdString(m_op.item());
    }

    return m_inStep < 0 ? s : s + QStringLiteral(" · %1%").arg(m_inStep);
}

} // namespace updraft::setup_ui
