#include "Handle.h"

#include "Peerless.h"
#include "updraft/httpserver/WebSocket.h"

#ifdef _MSC_VER
#pragma warning(disable : 4702) // unreachable code in the templates of Beast
#endif
#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>
#include <mutex>
#ifndef _WIN32
#include <sys/resource.h>
#endif

namespace updraft::http
{

void Handle::send(WebSocket::Message m) const
{
    if (!m_shared->open)
    {
        return;
    }

    {
        const std::lock_guard guard(m_shared->lock);

        m_shared->queued += m->size();
        m_shared->fresh.push_back(std::move(m));
    }

    const auto notice = [](Peerless& c)
    {
        c.takeFresh();
    };

    tell(notice);
}

} // namespace updraft::http
