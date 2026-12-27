#include "HubLine.h"

#include "updraft/live/EventReader.h"

#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::live
{

void HubLine::say(const News& n)
{
    beat = last = Clock::now();

    const std::string text = n.dump();
    if (socket)
    {
        socket->send(std::make_shared<const std::string>(text));
    }
    else if (stream)
    {
        stream->send(EventReader::event(text));
    }
    else
    {
        answer->send(200, text, { { "Content-Type", "application/json" }, { "Cache-Control", "no-store" } });
    }
}

void HubLine::end(const std::string& why)
{
    if (socket)
    {
        socket->close(why);
    }
    else if (stream)
    {
        stream->close();
    }
    else if (answer->connected())
    {
        answer->sendJson(200, base::Json().set("topics", base::Json::Object{}).set("over", why));
    }
}

} // namespace updraft::live
