#include "updraft/io/Detours.h"

#include "Table.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Url.h"

#include <mutex>

namespace updraft::io
{

using base::Url;

// ws and wss are the same servers as http and https.
std::string Detours::webScheme(const std::string& scheme)
{
    return scheme == "ws" ? "http" : scheme == "wss" ? "https" : scheme;
}

std::string Detours::origin(const std::string& text)
{
    const auto url = Url::parse(text);
    const std::string scheme = url ? webScheme(url->scheme()) : std::string();

    if (scheme != "http" && scheme != "https")
    {
        return {};
    }

    const int port = url->port() > 0 ? url->port() : scheme == "https" ? 443 : 80;

    return url->host().empty() ? std::string() : scheme + "://" + url->host() + ":" + std::to_string(port);
}

bool Detours::set(const std::string& from, Way to)
{
    const std::string name = origin(from);

    const auto target = Url::parse(to.url);
    const bool secure = target && target->scheme() == "https";
    if (name.empty() || !target || !target->isPlainServer() || (name.starts_with("https:") && !secure) ||
        (!to.tls.empty() && (!secure || pin(to.tls).empty())))
    {
        return false;
    }

    to.url = origin(to.url);

    Table& table = Table::get();
    const std::lock_guard lock(table.lock);

    table.ways[name] = std::move(to);

    return true;
}

void Detours::clear(const std::string& from)
{
    Table& table = Table::get();
    const std::lock_guard lock(table.lock);

    table.ways.erase(origin(from));
}

std::optional<Detours::Way> Detours::forUrl(const std::string& text)
{
    Way way;

    {
        Table& table = Table::get();
        const std::lock_guard lock(table.lock);

        if (table.ways.empty())
        {
            return std::nullopt;
        }

        const auto it = table.ways.find(origin(text));

        if (it == table.ways.end())
        {
            return std::nullopt;
        }

        way = it->second;
    }

    const auto asked = Url::parse(text);

    way.url += asked->path() + (asked->hasQuery() ? "?" + asked->query() : std::string());

    if (asked->scheme().starts_with("ws"))
    {
        way.url.replace(0, 4, "ws"); // http -> ws, https -> wss
    }

    return way;
}

std::string Detours::pin(const std::string& tls)
{
    std::string raw;

    for (std::size_t i = 0; i + 1 < tls.size(); i += 2)
    {
        const auto digit = [&tls](std::size_t at)
        {
            return std::string("0123456789abcdef").find(tls[at]);
        };

        if (digit(i) > 15 || digit(i + 1) > 15)
        {
            return {};
        }

        raw += char(digit(i) * 16 + digit(i + 1));
    }

    return tls.size() == 64 ? "sha256//" + base::Crypto::toBase64(raw) : std::string();
}

} // namespace updraft::io
