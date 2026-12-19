#include "updraft/io/QtNetwork.h"

#include <QNetworkAccessManager>
#include <QNetworkInformation>
#include <QNetworkProxy>

namespace updraft::io {

QtNetwork::QtNetwork()
    : m_nam(std::make_unique<QNetworkAccessManager>()), m_http(std::make_unique<QtHttpClient>(m_nam.get()))
{
}

QtNetwork::~QtNetwork() = default;

void QtNetwork::setProxy(const Proxy &p)
{
    const auto type = p.socks5 ? QNetworkProxy::Socks5Proxy : QNetworkProxy::HttpProxy;
    m_nam->setProxy(QNetworkProxy(type, QString::fromStdString(p.host), quint16(p.port), QString::fromStdString(p.user),
                                  QString::fromStdString(p.password)));
}

bool QtNetwork::metered()
{
    static const bool loaded = QNetworkInformation::loadDefaultBackend();   // platform backend; may be unavailable
    return loaded && QNetworkInformation::instance() && QNetworkInformation::instance()->isMetered();
}

} // namespace updraft::io
