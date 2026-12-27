#include "Transports.h"

#include "support/Rows.h"

void Transports::rows()
{
    ::updraft::test::Rows::newRow("std") << static_cast<bool>(false);
}

HttpServer::TransportFactory Transports::qt()
{
    return {};
}
