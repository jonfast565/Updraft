#include "Later.h"

#include "updraft/base/Text.h"
#include "updraft/httpserver/HttpServer.h"

void Later::write(std::string bytes)
{
    const auto head = bytes.find("\r\n\r\n");
    std::int64_t status = 500;

    if (bytes.size() > 12)
    {
        updraft::base::Text::toInt64(bytes.substr(9, 3), &status);
    }

    m_then(int(status), head == std::string::npos
                            ? updraft::base::Json()
                            : updraft::http::HttpServer::parseObject(std::string_view(bytes).substr(head + 4))
                                  .value_or(updraft::base::Json()));
}
