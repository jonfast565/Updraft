// +--------------------------------------------------------------------------------------------------+
// | File:        Transports.h                                                                        |
// | Description: The transports a suite runs the cases on: rows() adds one row per transport to the  |
// |              "qt" column, and qt() is the Qt transport for a row that asks for it.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/httpserver/HttpServer.h"

#include <cmath>
#include <cstring>

using updraft::http::HttpServer;

namespace updraft::test::httpserver_cases
{

// The transports a suite runs the cases on: rows() adds one row per transport to the "qt" column, and qt() is the
// Qt transport for a row that asks for it. Each suite defines these.
class Transports
{
public:
    static void rows();
    static HttpServer::TransportFactory qt();
};

} // namespace updraft::test::httpserver_cases

using namespace updraft::test::httpserver_cases;
