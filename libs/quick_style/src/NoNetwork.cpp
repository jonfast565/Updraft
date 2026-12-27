#include "NoNetwork.h"

#include "updraft/quick_style/Engine.h"

#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlNetworkAccessManagerFactory>
#include <QUrl>

namespace updraft::quick_style
{

QNetworkReply* NoNetwork::createRequest(Operation op, const QNetworkRequest& r, QIODevice* data)
{
    if (Engine::compiledIn(r.url()))
    {
        return QNetworkAccessManager::createRequest(op, r, data);
    }

    return QNetworkAccessManager::createRequest(GetOperation, QNetworkRequest(QUrl(QStringLiteral("qrc:/refused"))),
                                                nullptr);
}

} // namespace updraft::quick_style
