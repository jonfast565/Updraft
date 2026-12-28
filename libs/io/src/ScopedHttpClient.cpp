#include "updraft/io/ScopedHttpClient.h"

namespace updraft::io
{

ScopedHttpClient::~ScopedHttpClient()
{
    for (const auto& w : m_calls)
    {
        if (const auto call = w.lock())
        {
            call->abort();
        }
    }
}

std::shared_ptr<HttpCall> ScopedHttpClient::send(HttpRequest request, Handlers handlers)
{
    const auto matches = [](const std::weak_ptr<HttpCall>& w)
    {
        return w.expired();
    };

    std::erase_if(m_calls, matches);

    auto call = m_inner.send(std::move(request), std::move(handlers));

    if (call)
    {
        m_calls.push_back(call);
    }

    return call;
}

} // namespace updraft::io
