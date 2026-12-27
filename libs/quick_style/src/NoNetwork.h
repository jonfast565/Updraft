// +--------------------------------------------------------------------------------------------------+
// | File:        NoNetwork.h                                                                         |
// | Description: Refuses the QML engine every address that is not compiled into the program.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include <QGuiApplication>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QQmlAbstractUrlInterceptor>
#include <QQmlComponent>
#include <QQmlNetworkAccessManagerFactory>

namespace updraft::quick_style
{

class NoNetwork : public QNetworkAccessManager
{
public:
    using QNetworkAccessManager::QNetworkAccessManager;

protected:
    QNetworkReply* createRequest(Operation op, const QNetworkRequest& r, QIODevice* data) override;
};

} // namespace updraft::quick_style
