// +--------------------------------------------------------------------------------------------------+
// | File:        QtTransport.h                                                                       |
// | Description: The Qt adapter for HttpServer: QTcpServer, or QSslServer for HTTPS.                 |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"
#include "updraft/httpserver_qt/Export.h"

namespace updraft::http
{

// The Qt adapter for HttpServer: QTcpServer, or QSslServer for HTTPS. Handlers run on the thread that called start(),
// which needs a Qt event loop. Set as HttpServer::Options::transport.
class UPDRAFT_HTTPSERVER_QT_EXPORT QtTransport
{
public:
    static HttpServer::TransportFactory factory();
};

} // namespace updraft::http
