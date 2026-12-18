#include "updraft/agent/Schedule.h"

#include <QJsonArray>
#include <QUrl>

namespace updraft::agent {

std::optional<QNetworkProxy> parseProxy(const QString &url, QString *error)
{
    const QUrl u(url);
    const QString scheme = u.scheme().toLower();
    if (!u.isValid() || u.host().isEmpty()) { if (error) *error = QStringLiteral("proxy must look like http://host:port"); return std::nullopt; }
    QNetworkProxy::ProxyType type;
    int defaultPort;
    if (scheme == u"http" || scheme == u"https") { type = QNetworkProxy::HttpProxy; defaultPort = scheme == u"https" ? 443 : 3128; }
    else if (scheme == u"socks5") { type = QNetworkProxy::Socks5Proxy; defaultPort = 1080; }
    else { if (error) *error = QStringLiteral("unsupported proxy scheme '%1' (use http, https or socks5)").arg(scheme); return std::nullopt; }
    return QNetworkProxy(type, u.host(), u.port(defaultPort), u.userName(), u.password());
}

} // namespace updraft::agent
