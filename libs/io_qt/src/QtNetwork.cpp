#include "updraft/io/QtNetwork.h"

#include <QNetworkAccessManager>
#include <QNetworkProxy>

namespace updraft::io
{

QtNetwork::QtNetwork()
    : m_nam(std::make_unique<QNetworkAccessManager>()),
      m_http(std::make_unique<QtHttpClient>(m_nam.get()))
{}

QtNetwork::~QtNetwork() = default;

void QtNetwork::setProxy(const Proxy& p)
{
    const auto type = p.socks5 ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy;

    m_nam->setProxy(QNetworkProxy(type, QString::fromStdString(p.host), quint16(p.port), QString::fromStdString(p.user),
                                  QString::fromStdString(p.password)));
}

} // namespace updraft::io
