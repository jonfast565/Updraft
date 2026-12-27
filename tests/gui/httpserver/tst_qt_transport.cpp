// libs/httpserver on the Qt transport (httpserver_qt): QTcpServer and QSslServer on the Qt loop. The cases are
// tests/httpserver/HttpServerCases.h.
#include "../../httpserver/HttpServerCases.h"
#include "updraft/httpserver_qt/QtTransport.h"

void Transports::rows()
{
    ::updraft::test::Rows::newRow("qt") << static_cast<bool>(true);
}

HttpServer::TransportFactory Transports::qt()
{
    return updraft::http::QtTransport::factory();
}

UPDRAFT_CASE(TstHttpServer, answersAndRefuses)
UPDRAFT_CASE(TstHttpServer, answersLaterOrNotAtAll)
UPDRAFT_CASE(TstHttpServer, answersFromAnotherThread)
UPDRAFT_CASE(TstHttpServer, sendsALargeAnswer)
UPDRAFT_CASE(TstHttpServer, servesFilesInRanges)
UPDRAFT_CASE(TstHttpServer, readsByteRanges)
UPDRAFT_DATA_CASE(TstHttpServer, servesHttps)
UPDRAFT_CASE(TstHttpServer, survivesTlsClientsThatReset)
UPDRAFT_CASE(TstHttpServer, refusesUnusableTlsFiles)
UPDRAFT_CASE(TstHttpServer, refusesABadBindAddress)
