#include "updraft/console_core/ServerAccount.h"

#include <QJsonObject>
#include <QPointer>

namespace updraft::fleet_ui
{

ServerAccount::ServerAccount(QtFleetClient* client, const FleetTrust* trust, QObject* parent)
    : QObject(parent),
      m_client(client),
      m_trust(trust)
{
    const auto onConnectionChanged = [this](bool ok)
    {
        if (ok)
        {
            ask();
        }
    };

    connect(client, &QtFleetClient::connectionChanged, this, onConnectionChanged);
    connect(trust, &FleetTrust::changed, this, &ServerAccount::changed);
}

void ServerAccount::ask()
{
    auto done = [this, self = QPointer(this)](int status, const QJsonObject& body)
    {
        if (self && status == 200)
        {
            set(body.value(u"signer").toObject().value(u"account").toString());
        }
    };

    m_client->request("GET", QStringLiteral("/admin/signer"), {}, std::move(done));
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
    const Account* account = file ? file->find(m_account.toStdString()) : nullptr;

    return !account || account->allows(Right::kPolicy);
}

} // namespace updraft::fleet_ui
