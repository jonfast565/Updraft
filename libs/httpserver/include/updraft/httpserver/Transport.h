// +--------------------------------------------------------------------------------------------------+
// | File:        Transport.h                                                                         |
// | Description: What accepts connections for an HttpServer and feeds their bytes to an Intake.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/Export.h"

#include <cstdint>
#include <string>

namespace updraft::http
{

// What accepts connections for an HttpServer and feeds their bytes to an Intake. The default is the Asio
// transport (plain, or TLS by OpenSSL); libs/httpserver_qt adapts Qt's QTcpServer / QSslServer.
class UPDRAFT_HTTPSERVER_EXPORT Transport
{
public:
    virtual ~Transport() = default;
    virtual bool start(std::string* err) = 0;
    virtual std::uint16_t port() const = 0;
};

} // namespace updraft::http
