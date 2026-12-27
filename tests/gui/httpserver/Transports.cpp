#include "../../httpserver/Transports.h"

#include "support/Rows.h"
#include "updraft/httpserver_qt/QtTransport.h"

void Transports::rows()
{
    ::updraft::test::Rows::newRow("qt") << static_cast<bool>(true);
}

HttpServer::TransportFactory Transports::qt()
{
    return updraft::http::QtTransport::factory();
}
