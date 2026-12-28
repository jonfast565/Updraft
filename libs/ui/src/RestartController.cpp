#include "updraft/ui/RestartController.h"

#include "updraft/ui/Moments.h"
#include "updraft/ui_style/Icons.h"

namespace updraft::ui
{

using client::RestartPlan;

RestartController::RestartController(const QStringList& agents, notify::Notifier* notifier, QObject* parent,
                                     int everyMs)
    : QObject(parent),
      m_notifier(notifier)
{
    m_action.setIcon(ui_style::icon(ui_style::Glyph::Power));
    m_action.setVisible(false);
    connect(&m_action, &QAction::triggered, this, &RestartController::open);

    for (const QString& name : agents)
    {
        auto otherClient = std::make_unique<client::RestartClient>(m_reactor, name.toStdString());

        otherClient->setEvery(std::chrono::milliseconds(everyMs));

        const auto onPlanChanged = [this, from = otherClient.get()](const std::optional<RestartPlan>& p)
        {
            onPlan(from, p);
        };

        otherClient->onChanged(onPlanChanged);
        m_clients.push_back(std::move(otherClient));
    }
}

RestartController::~RestartController()
{
    delete m_notice;
}

void RestartController::start()
{
    for (const auto& c : m_clients)
    {
        c->start();
    }
}

QDateTime RestartController::at(const RestartPlan& p)
{
    return QDateTime::fromSecsSinceEpoch(
        std::chrono::duration_cast<std::chrono::seconds>(p.at.time_since_epoch()).count());
}

void RestartController::onPlan(client::RestartClient* from, const std::optional<RestartPlan>& plan)
{
    if (!plan)
    {
        return from == m_from ? forget() : void();
    }

    if (m_from && from != m_from)
    {
        return; // one at a time: the machine restarts once
    }

    const bool moved = !m_plan || m_plan->at != plan->at;

    m_from = from;
    m_plan = plan;

    const QString when = Moments::ahead(at(*plan));

    m_action.setText(tr("Restarts %1…").arg(when));
    m_action.setVisible(true);

    if (m_notice)
    {
        m_notice->setPlan(*plan);
    }

    if (plan->phase == RestartPlan::Phase::Warning && m_warnedFor != plan->at)
    {
        m_warnedFor = plan->at;
        return open();
    }

    if (!moved || plan->phase != RestartPlan::Phase::Planned)
    {
        return;
    }

    m_notifier->notify(
        {
            QStringLiteral("restart"),
            QStringLiteral("restart/") + QString::fromStdString(plan->command + "/") + at(*plan).toString(Qt::ISODate),
            tr("Restart planned"), tr("This computer restarts %1.").arg(when), notify::Severity::Warning,
            QStringLiteral("window")
        });
}

void RestartController::forget()
{
    m_plan.reset();
    m_from = nullptr;
    m_action.setVisible(false);
    drop();
}

void RestartController::open()
{
    if (!m_plan)
    {
        return;
    }

    if (!m_notice)
    {
        m_notice = new RestartNotice(*m_plan);
        connect(m_notice, &RestartNotice::closed, this, &RestartController::drop);
        connect(m_notice, &RestartNotice::postponeRequested, this, &RestartController::postpone);
    }

    m_notice->show();
}

// Not at once: it may be its own button that closes it.
void RestartController::drop()
{
    if (!m_notice)
    {
        return;
    }

    m_notice->window()->hide();
    m_notice->deleteLater();
    m_notice = nullptr;
}

void RestartController::postpone(int minutes)
{
    if (!m_from)
    {
        return;
    }

    const auto done = [this](const std::string& error)
    {
        if (!m_notice)
        {
            return;
        }

        if (error.empty())
        {
            return drop();
        }

        m_notice->setProblem(
            error == "limit" ? tr("It can't be put off any longer. Save your work.")
                             : tr("It could not be put off (%1). Save your work.").arg(QString::fromStdString(error)));
    };

    m_from->postpone(minutes, done);
}

} // namespace updraft::ui
