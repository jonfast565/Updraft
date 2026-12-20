// libs/httpserver on its std transport (sockets and OpenSSL); tests/gui/httpserver/tst_qt_transport runs the same
// cases on the Qt one.
#include "HttpServerCases.h"

void Transports::rows() { ::updraft::test::Rows::newRow("std") << static_cast<bool>(false); }
HttpServer::TransportFactory Transports::qt() { return {}; }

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
