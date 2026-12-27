#include "updraft/ws_client/Client.h"

#include "Nowhere.h"
#include "Socket.h"
#include "SystemTrust.h"
#include "Target.h"
#include "updraft/base/Url.h"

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

std::unique_ptr<asio::ssl::context> tlsFor(const Client::Options& o, const std::string& host)
{
    auto ctx = std::make_unique<asio::ssl::context>(asio::ssl::context::tls_client);
    SSL_CTX_set_min_proto_version(ctx->native_handle(), TLS1_2_VERSION);
    ctx->set_verify_mode(asio::ssl::verify_peer);

    if (o.caFile.empty())
    {
        return SystemTrust::apply(*ctx, host) ? std::move(ctx) : nullptr;
    }

    error_code e;
    ctx->load_verify_file(o.caFile, e);
    ctx->set_verify_callback(asio::ssl::host_name_verification(host));
    return e ? nullptr : std::move(ctx);
}

}

Client::Client(Options o)
{
    const auto t = Target::of(o);

    if (t && !t->tls)
    {
        d = std::make_unique<Socket<beast::tcp_stream>>(std::move(o), *t, nullptr);
    }

    if (t && t->tls)
    {
        if (auto ctx = tlsFor(o, t->host))
        {
            auto& ref = *ctx;
            d = std::make_unique<Socket<asio::ssl::stream<beast::tcp_stream>>>(std::move(o), *t, std::move(ctx), ref);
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
