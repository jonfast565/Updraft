#include "updraft/fleet_ui/ServerAccount.h"

#include <QJsonObject>
#include <QPointer>

namespace updraft::fleet_ui
{

ServerAccount::ServerAccount(QtFleetClient* client, const FleetTrust* trust, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_trust(trust)
{
    connect(client, &QtFleetClient::connectionChanged, this,
            [this](bool ok)
            {
                if (ok)
                {
                    ask();
                }
            });
    connect(trust, &FleetTrust::changed, this, &ServerAccount::changed);
}

void ServerAccount::ask()
{
    m_client->request("GET", QStringLiteral("/admin/signer"), {},
                      [this, self = QPointer(this)](int status, const QJsonObject& body)
                      {
                          if (self && status == 200)
                          {
                              set(body.value(u"signer").toObject().value(u"account").toString());
                          }
                      });
}

void ServerAccount::set(const QString& account)
{
    m_account = account;
    emit changed();
}

bool ServerAccount::approves() const
{
    if (m_account.isEmpty())
    {
        return false;
    }

    const auto& file = m_trust->trust().file();
    const Account* a = file ? file->find(m_account.toStdString()) : nullptr;
    return !a || a->allows(Right::kPolicy);
}

} // namespace updraft::fleet_ui
