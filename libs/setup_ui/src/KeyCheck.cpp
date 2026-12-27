#include "updraft/setup_ui/KeyCheck.h"

#include "updraft/io/QtHttpClient.h"

#include <QUrl>

namespace updraft::setup_ui
{

using setup::ActivationClient;
using setup::ActivationOutcome;

KeyCheck::KeyCheck(setup::SetupSession& session, ActivityLog* log, QObject* parent)
    : QObject(parent),
      m_session(session),
      m_log(log),
      m_http(std::make_unique<io::QtHttpClient>(&m_network)),
      m_client(std::make_unique<ActivationClient>(*m_http))
{}

void KeyCheck::forget()
{
    if (m_running)
    {
        return;
    }

    m_status.clear();
    m_problem.clear();
    m_retry = false;
    emit changed();
}

void KeyCheck::start()
{
    if (m_running)
    {
        return;
    }

    forget();
    m_running = true;
    m_status = QObject::tr("Checking your license…");
    m_log->add(QStringLiteral("Activation: checking license %1 with %2")
                   .arg(QString::fromStdString(ActivationClient::maskKey(m_session.activationKey())),
                        QUrl(QString::fromStdString(m_session.activation().url)).host()));
    emit changed();
    m_client->start(m_session.activationRequest(),
                    [this](const ActivationOutcome& o)
                    {
                        answered(o);
                    });
}

void KeyCheck::answered(const ActivationOutcome& o)
{
    m_running = false;
    m_status.clear();

    std::string why;
    if (!m_session.acceptActivation(o, &why))
    {
        m_problem = QString::fromStdString(why);
        m_retry = o.status == ActivationOutcome::Unreachable;
        m_log->add(QStringLiteral("Activation: ") + m_problem);
        emit changed();
        return;
    }

    const bool online = o.status == ActivationOutcome::Approved;
    m_log->add(online ? QStringLiteral("Activation: approved")
                      : QStringLiteral("Activation: server unreachable; continuing without activation"));
    m_status = !online ? QObject::tr("The activation server could not be reached; setup continues without activation.")
               : o.message.empty() ? QObject::tr("License activated.")
                                   : QString::fromStdString(o.message);
    emit changed();
    emit approved();
}

} // namespace updraft::setup_ui
