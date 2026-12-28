#include "updraft/live/Transports.h"

#include "updraft/live/Transport.h"

namespace updraft::live
{

const std::vector<Transport>& Transports::all()
{
    static const std::vector<Transport> transports = { Transport::WebSocket, Transport::Events, Transport::Poll };

    return transports;
}

const char* Transports::name(Transport t)
{
    return t == Transport::WebSocket ? "websocket" : t == Transport::Events ? "sse" : "poll";
}

std::optional<Transport> Transports::fromName(std::string_view name)
{
    for (const Transport t : all())
    {
        if (name == Transports::name(t))
        {
            return t;
        }
    }

    return std::nullopt;
}

} // namespace updraft::live
