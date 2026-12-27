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

    QueuedFetch q;
    q.command = o["command"].asString();
    q.fetch.name = o["name"].asString();
    q.fetch.url = o["url"].asString();
    q.fetch.sha256 = o["sha256"].asString();
    q.fetch.size = o["size"].integer().value_or(0);
    q.seq = o["seq"].integer().value_or(0);

    if (q.command.empty() || !fleet::Fetch::validName(q.fetch.name) || !fleet::Fetch::validUrl(q.fetch.url))
    {
        return std::nullopt;
    }

    if (!hexHash(q.fetch.sha256) || q.fetch.size <= 0 || q.fetch.size > fleet::Fetch::kMaxSize || q.seq < 0)
    {
        return std::nullopt;
    }

    return q;
}

} // namespace updraft::agent
