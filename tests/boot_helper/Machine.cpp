#include "Machine.h"

#include "updraft/httpserver/HttpServer.h"

using namespace updraft;

Machine::Machine()
{
    http::HttpServer::Options free;
    free.bindAddress = "127.0.0.1";
    const auto ignoreRequest = [](const auto&, const auto&) {};
    http::HttpServer probe(free, ignoreRequest);
    std::string why;

    REQUIRE_MESSAGE(probe.start(&why), why);
    o.config.network.httpPort = probe.port();
}
