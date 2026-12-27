#include "SlowServer.h"

#include "updraft/base/Text.h"
#include "updraft/io/HttpCall.h"
#include "updraft/io/HttpRequest.h"

#include <memory>

using namespace updraft;

std::shared_ptr<io::HttpCall> SlowServer::send(io::HttpRequest r, Handlers h)
{
    if (base::Text::contains(r.url, "/v1/report"))
    {
        asked.push_back(std::move(r));
        open.push_back(std::move(h));
    }

    return std::make_shared<Call>();
}
