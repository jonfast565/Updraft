#include "updraft/fleet_ui/ConfirmDesk.h"

#include <QJsonDocument>
#include <QPointer>
#include <utility>

namespace updraft::fleet_ui
{

ConfirmDesk::ConfirmDesk(QtFleetClient* client, QObject* parent)
    : QObject(parent),
      m_client(client)
{
    client->setConfirm(
        [self = QPointer(this)](std::function<void(bool)> then)
        {
            self ? self->ask(std::move(then)) : then(false);
        });
}

ConfirmDesk::~ConfirmDesk() = default;

void ConfirmDesk::ask(std::function<void(bool)> then)
{
    m_waiting.push_back(std::move(then));

    if (m_waiting.size() > 1)
    {
        return;
    }

    m_problem.clear();
    emit changed();
    emit asked();
}

void ConfirmDesk::confirm(const QString& code)
{
    if (m_busy || m_waiting.empty() || code.trimmed().isEmpty())
    {
        return;
    }

    m_busy = true;
    m_problem.clear();
    emit changed();
    const QByteArray body =
        QJsonDocument(QJsonObject{ { QStringLiteral("code"), code.trimmed() } }).toJson(QJsonDocument::Compact);
    m_client->request("POST", QStringLiteral("/admin/session/confirm"), body,
                      [self = QPointer(this), round = m_round](int status, const QJsonObject& answer)
                      {
                          if (!self || round != self->m_round)
                          {
                              return;
                          }

                          self->m_busy = false;

                          if (status == 200)
                          {
                              return self->tell(true);
                          }

                          const QString why = answer[u"message"].toString();
                          self->m_problem = status == 0     ? tr("Can't reach the fleet server.")
                                            : why.isEmpty() ? tr("The server refused it (HTTP %1).").arg(status)
                                                            : why;
                          emit self->changed();
                      });
}

void ConfirmDesk::close()
{
    if (!m_waiting.empty())
    {
        tell(false);
    }
}

void ConfirmDesk::tell(bool confirmed)
{
    ++m_round;
    m_busy = false;
    const auto waiting = std::exchange(m_waiting, {}); // one of them may lead to the next question
    emit changed();
    emit finished();

    for (const auto& then : waiting)
    {
        then(confirmed);
    }
}

} // namespace updraft::fleet_ui
