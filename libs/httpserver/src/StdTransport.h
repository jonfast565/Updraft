#pragma once
#include "updraft/httpserver/Transport.h"

namespace updraft::http {

class StdTransport {
public:
    static std::unique_ptr<Transport> make(const HttpServer::Options &o, const HttpServer::Handler &h);
};

} // namespace updraft::http
