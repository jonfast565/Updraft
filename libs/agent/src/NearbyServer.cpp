#include "updraft/agent/NearbyServer.h"

#include "updraft/agent/NearbyPass.h"
#include "updraft/base/Crypto.h"
#include "updraft/httpserver/HttpServer.h"
#include "updraft/package/Package.h"

#include <algorithm>
#include <chrono>

namespace updraft::agent
{

using http::Request;
using http::ResponderPtr;

namespace
{

constexpr std::string_view kPrefix = "/package/";

bool isSha256(std::string_view s)
{
    return s.size() == 64 && std::all_of(s.begin(), s.end(),
                                         [](char c)
                                         {
                                             return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                         });
}

} // namespace

NearbyServer::NearbyServer(io::Scheduler& scheduler, NearbyConfig config, Log log)
    : m_config(std::move(config)),
      m_log(std::move(log)),
      m_retry(scheduler)
{
    m_retry.setRepeating(true);
    m_retry.setCallback(
        [this]
        {
            listen();
        });
}

NearbyServer::~NearbyServer()
{
    m_stop = true;
    m_http.reset(); // no handler runs after this

    if (m_scan.joinable())
    {
        m_scan.join();
    }
}

std::uint16_t NearbyServer::port() const
{
    return m_http ? m_http->port() : 0;
}

void NearbyServer::start(std::vector<std::string> cached)
{
    m_scan = std::thread(
        [this, cached = std::move(cached)]
        {
            for (const std::string& path : cached)
            {
                if (m_stop)
                {
                    return;
                }

                if (!pkg::Package::inspect(path))
                {
                    continue; // a vendor's installer, or no longer there
                }

                if (const auto digest = base::Sha256::file(path))
                {
                    offer(base::Crypto::toHex(*digest), path);
                }
            }
        });
    listen();

    if (!m_http)
    {
        m_retry.start(std::chrono::seconds(kRetrySec));
    }
}

void NearbyServer::listen()
{
    http::HttpServer::Options o;
    o.bindAddress = m_config.bind;
    o.port = m_config.port;
    auto server = std::make_unique<http::HttpServer>(o,
                                                     [this](const ResponderPtr& r, const Request& q)
                                                     {
                                                         handle(r, q);
                                                     });
    const std::string where = m_config.bind + " port " + std::to_string(m_config.port);

    std::string why;
    if (!server->start(&why))
    {
        if (!std::exchange(m_told, true))
        {
            m_log("warn", "nearby: cannot serve packages on " + where + ": " + why + "; trying again every minute");
        }

        return;
    }

    m_http = std::move(server);
    m_retry.stop();
    m_log("info", "nearby: serving cached packages on " + where);
}

void NearbyServer::offer(const std::string& sha256, const std::string& path)
{
    const std::lock_guard g(m_mutex);
    std::erase_if(m_offers,
                  [&](const auto& e)
                  {
                      return e.second == path;
                  }); // the file was replaced
    m_offers[sha256] = path;
}

void NearbyServer::believe(const TrustFile& fleet)
{
    const std::lock_guard g(m_mutex);
    m_fleet = std::make_shared<const TrustFile>(fleet);
}

std::string NearbyServer::refusal(const Request& q) const
{
    const auto fleet = [this]
    {
        const std::lock_guard g(m_mutex);
        return m_fleet;
    }();
    return fleet ? NearbyPass::problem(q.header("authorization"), q.path, *fleet, base::Time::now())
                 : "this machine has no trust file yet";
}

std::string NearbyServer::fileFor(const std::string& sha256) const
{
    const std::lock_guard g(m_mutex);
    const auto it = m_offers.find(sha256);
    return it == m_offers.end() ? std::string() : it->second;
}

void NearbyServer::handle(const ResponderPtr& r, const Request& q)
{
    if (q.method != "GET" && q.method != "HEAD")
    {
        return r->send(405, "", { { "Allow", "GET, HEAD" } });
    }

    if (const std::string why = refusal(q); !why.empty())
    {
        return r->send(403, why + "\n");
    }

    const std::string sha = q.path.starts_with(kPrefix) ? q.path.substr(kPrefix.size()) : std::string();
    const std::string file = isSha256(sha) ? fileFor(sha) : std::string();

    if (file.empty())
    {
        return r->send(404, "not found\n");
    }

    // Counted until the last byte went out or the client left: the answer holds the count.
    const std::shared_ptr<void> slot(nullptr,
                                     [n = m_transfers](void*)
                                     {
                                         --*n;
                                     });

    if (++*m_transfers > kMaxTransfers)
    {
        return r->send(503, "busy\n", { { "Retry-After", "30" } });
    }

    r->sendFile(file, q, { { "Content-Type", "application/octet-stream" } }, slot);
}

} // namespace updraft::agent
