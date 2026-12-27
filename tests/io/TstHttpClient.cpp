// io::HttpClient on curl and io::EventLoop, served by libs/httpserver; the Qt backends run the same cases in
// tests/gui/io/tst_io_qt.
#include "TstHttpClient.h"

UPDRAFT_CASE(TstHttpClient, goesThroughAProxy)
UPDRAFT_CASE(TstHttpClient, checksTlsAgainstTheSystemStore)
UPDRAFT_CASE(TstHttpClient, followsTheProxyResolver)
UPDRAFT_CASE(TstHttpClient, getsAResponse)
UPDRAFT_CASE(TstHttpClient, sendsMethodBodyAndHeaders)
UPDRAFT_CASE(TstHttpClient, redirectsAndErrorStatusesAreResponses)
UPDRAFT_CASE(TstHttpClient, transportFailuresAreNetworkErrors)
UPDRAFT_CASE(TstHttpClient, timesOutWhenTheServerGoesQuiet)
UPDRAFT_CASE(TstHttpClient, cancelsAndAborts)
UPDRAFT_CASE(TstHttpClient, pullModeReadsAtTheCallersPace)
UPDRAFT_CASE(TstHttpClient, readsFileUrls)
