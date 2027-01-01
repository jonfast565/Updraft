#include "updraft/ws_client/Client.h"

#include "Nowhere.h"
#include "PinnedKey.h"
#include "Socket.h"
#include "SystemTrust.h"
#include "Target.h"
#include "updraft/base/Url.h"
#include "updraft/io/Detours.h"

#include <boost/asio.hpp>
#include <boost/asio/ssl.hpp>
#include <boost/beast.hpp>
#include <boost/beast/ssl.hpp>
#include <boost/beast/websocket.hpp>
#include <boost/beast/websocket/ssl.hpp>

namespace updraft::ws
{

namespace asio = boost::asio;
namespace beast = boost::beast;
using boost::system::error_code;

namespace
{

std::unique_ptr<asio::ssl::context> tlsFor(const Client::Options& o, const std::string& host, const std::string& pin)
{
    auto ctx = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_client);

    SSL_CTX_set_min_proto_version(ctx->native_handle(), TLS1_2_VERSION);
    ctx->set_verify_mode(asio::ssl::verify_peer);

    if (!pin.empty())
    {
        ctx->set_verify_callback(PinnedKey(pin)); // the fleet's own word for this key, in place of an authority's
        return ctx;
    }

    if (o.caFile.empty())
    {
        return SystemTrust::apply(*ctx, host) ? std::move(ctx) : nullptr;
    }

    error_code error;

    ctx->load_verify_file(o.caFile, error);
    ctx->set_verify_callback(asio::ssl::host_name_verification(host));
    return error ? nullptr : std::move(ctx);
}

}

Client::Client(Options o)
{
    const auto detour = io::Detours::forUrl(o.url);

    if (detour)
    {
        o.url = detour->url;
    }

    const auto target = Target::of(o);

    if (target && !target->tls)
    {
        d = std::make_unique<Socket<beast::tcp_stream>>(std::move(o), *target, nullptr);
    }

    if (target && target->tls)
    {
        if (auto ctx = tlsFor(o, target->host, detour ? detour->tls : std::string()))
        {
            auto& ref = *ctx;

            d = std::make_unique<Socket<asio::ssl::stream<beast::tcp_stream>>>(std::move(o), *target, std::move(ctx),
                                                                               ref);
        }
    }

    if (!d)
    {
        d = std::make_unique<Nowhere>();
    }
}

Client::~Client()
{
    d->close();
}

void Client::open(Events events)
{
    d->open(std::move(events));
}

void Client::send(std::string message)
{
    d->send(std::move(message));
}

std::size_t Client::queued() const
{
    return d->queued();
}

void Client::close()
{
    d->close();
}

void Client::drop()
{
    d->drop();
}

int Client::status() const
{
    return d->status();
}

std::string Client::answered(const std::string& header) const
{
    return d->answered(header);
}

} // namespace updraft::ws
