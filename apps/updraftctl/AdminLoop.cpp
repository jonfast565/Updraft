#include "AdminLoop.h"

#include "updraft/results/Collector.h"

#include <cstdio>
#include <memory>

using namespace updraft;

results::Collector::Get AdminLoop::get()
{
    return [this](const std::string& path, results::Collector::Reply done)
    {
        io::HttpRequest r;
        r.method = "GET";
        r.url = m_server + path;
        r.timeoutMs = 30000;
        r.setHeader("Authorization", "Bearer " + m_token); // redirects are not followed: the token stays here

        struct State
        {
            int status = 0;
            std::string body;
            std::weak_ptr<io::HttpCall> call;
        };

        auto st = std::make_shared<State>();
        io::HttpClient::Handlers h;
        h.onResponse = [st](const io::HttpResponse& resp)
        {
            st->status = resp.status;
            return true;
        };

        h.onData = [st](std::string_view chunk)
        {
            st->body.append(chunk);
            return true;
        };

        h.onDone = [this, st, done = std::move(done)](const base::Error* e)
        {
            auto finishCall = [this, st, done, failed = e != nullptr]
            {
                if (const auto c = st->call.lock())
                {
                    m_calls.erase(c);
                }

                done(failed ? 0 : st->status, base::Json::parse(st->body).value_or(base::Json()));
            };

            m_loop.post(std::move(finishCall));
        };

        const auto call = m_client.send(r, std::move(h));
        st->call = call;
        m_calls.insert(call);
    };
}
