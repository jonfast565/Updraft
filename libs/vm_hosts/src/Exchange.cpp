#include "Exchange.h"

#include "updraft/vm_hosts/ProxmoxApi.h"

namespace updraft::vm_hosts
{

ProxmoxApi::Answer Exchange::run(io::HttpRequest request)
{
    io::HttpClient::Handlers handlers;

    handlers.onResponse = [this](const io::HttpResponse& head)
    {
        m_status = head.status;
        return true;
    };

    handlers.onData = [this](std::string_view chunk)
    {
        return take(chunk);
    };

    handlers.onDone = [this](const base::Error* e)
    {
        done(e != nullptr);
    };

    m_call = m_http.send(std::move(request), std::move(handlers));

    if (!m_finished)
    {
        m_loop.run();
    }

    if (!m_failed)
    {
        return { m_status, std::move(m_body), {} };
    }

    return
    {
        0,
        {},
        m_call && m_call->insecure()   ? "the server's certificate is not trusted (vms.proxmox.ca_file)"
        : m_call && m_call->timedOut() ? "the server did not answer in time"
                                       : "no connection to the server, or it broke off"
    };
}

bool Exchange::take(std::string_view chunk)
{
    if (m_body.size() + chunk.size() > ProxmoxApi::kMaxAnswer)
    {
        return false;
    }

    m_body.append(chunk);
    return true;
}

} // namespace updraft::vm_hosts
