#include "QueuedReader.h"

#include "updraft/agent/QueuedFetch.h"
#include "updraft/base/Json.h"

namespace updraft::agent
{

std::optional<QueuedFetch> QueuedReader::read(const base::Json& o)
{
    if (!o.isObject())
    {
        return std::nullopt;
    }

    QueuedFetch fetch;
    fetch.command = o["command"].asString();
    fetch.fetch.name = o["name"].asString();
    fetch.fetch.url = o["url"].asString();
    fetch.fetch.sha256 = o["sha256"].asString();
    fetch.fetch.size = o["size"].integer().value_or(0);
    fetch.seq = o["seq"].integer().value_or(0);

    if (fetch.command.empty() || !fleet::Fetch::validName(fetch.fetch.name) || !fleet::Fetch::validUrl(fetch.fetch.url))
    {
        return std::nullopt;
    }

    if (!hexHash(fetch.fetch.sha256) || fetch.fetch.size <= 0 || fetch.fetch.size > fleet::Fetch::kMaxSize ||
        fetch.seq < 0)
    {
        return std::nullopt;
    }

    return fetch;
}

} // namespace updraft::agent
