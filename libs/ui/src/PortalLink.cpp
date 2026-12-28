#include "updraft/ui/PortalLink.h"

namespace updraft::ui
{

std::vector<std::string> PortalLink::names(const QStringList& l)
{
    std::vector<std::string> list;

    for (const QString& s : l)
    {
        list.push_back(s.toStdString());
    }

    return list;
}

PortalLink::PortalLink(const QStringList& agents, QObject* parent)
    : QObject(parent),
      m_client(m_reactor, names(agents)),
      m_pictures(
          [this](const QString& hash)
          {
              m_client.wantIcon(hash.toStdString());
          })
{
    client::PortalClient::Listener listener;

    listener.changed = [this, was = false]() mutable
    {
        if (m_client.connected() && !was)
        {
            m_pictures.tryAgain();
        }

        was = m_client.connected();
        emit changed();
    };

    listener.progress = [this](const std::string& id)
    {
        emit progressed(QString::fromStdString(id));
    };

    listener.details = [this](const std::string& id)
    {
        emit detailed(QString::fromStdString(id));
    };

    listener.icon = [this](const std::string& hash, const std::string& png)
    {
        m_pictures.put(QString::fromStdString(hash), QByteArray::fromStdString(png));
    };

    listener.answered = [this](const std::string& verb, const std::string& id, const std::string& why)
    {
        emit answered(QString::fromStdString(verb), QString::fromStdString(id), QString::fromStdString(why));
    };

    listener.other = [this](const std::string& event)
    {
        emit happened(QString::fromStdString(event));
    };

    m_client.setListener(std::move(listener));
}

} // namespace updraft::ui
