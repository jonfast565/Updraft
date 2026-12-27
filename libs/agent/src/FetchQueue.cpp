#include "updraft/agent/FetchQueue.h"

#include "updraft/base/Json.h"

#include <algorithm>

namespace updraft::agent
{

using base::Json;

namespace
{

// One saved entry, checked as strictly as the signed command it came from was.
class QueuedReader
{
public:
    static std::optional<QueuedFetch> read(const Json& o)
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

private:
    static bool hexHash(std::string_view s)
    {
        return s.size() == 64 && std::all_of(s.begin(), s.end(),
                                             [](char c)
                                             {
                                                 return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f');
                                             });
    }
};

} // namespace

bool FetchQueue::holds(std::string_view command) const
{
    return std::any_of(m_waiting.begin(), m_waiting.end(),
                       [&](const QueuedFetch& q)
                       {
                           return q.command == command;
                       });
}

bool FetchQueue::push(QueuedFetch f)
{
    if (full() || holds(f.command))
    {
        return false;
    }

    m_waiting.push_back(std::move(f));
    return true;
}

std::optional<QueuedFetch> FetchQueue::next()
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [](const QueuedFetch& q)
                                 {
                                     return !q.held;
                                 });

    if (it == m_waiting.end())
    {
        return std::nullopt;
    }

    QueuedFetch q = std::move(*it);
    m_waiting.erase(it);
    return q;
}

QueuedFetch* FetchQueue::find(std::string_view command)
{
    const auto it = std::find_if(m_waiting.begin(), m_waiting.end(),
                                 [&](const QueuedFetch& q)
                                 {
                                     return q.command == command;
                                 });
    return it == m_waiting.end() ? nullptr : &*it;
}

bool FetchQueue::remove(std::string_view command)
{
    return std::erase_if(m_waiting,
                         [&](const QueuedFetch& q)
                         {
                             return q.command == command;
                         }) > 0;
}

bool FetchQueue::hold(std::string_view command, bool held)
{
    QueuedFetch* q = find(command);

    if (q)
    {
        q->held = held;
    }

    return q != nullptr;
}

bool FetchQueue::held(std::string_view command) const
{
    return std::any_of(m_waiting.begin(), m_waiting.end(),
                       [&](const QueuedFetch& q)
                       {
                           return q.command == command && q.held;
                       });
}

std::vector<QueuedFetch> FetchQueue::takeAll()
{
    std::vector<QueuedFetch> all(std::make_move_iterator(m_waiting.begin()), std::make_move_iterator(m_waiting.end()));
    m_waiting.clear();
    return all;
}

std::string FetchQueue::toJson() const
{
    if (m_waiting.empty())
    {
        return "[]";
    }

    Json list;

    for (const QueuedFetch& q : m_waiting)
    {
        Json o;
        o.set("command", q.command)
            .set("name", q.fetch.name)
            .set("url", q.fetch.url)
            .set("sha256", q.fetch.sha256)
            .set("size", q.fetch.size)
            .set("seq", q.seq);
        list.push(o);
    }

    return list.dump();
}

FetchQueue FetchQueue::fromJson(std::string_view json, std::vector<std::string>* dropped)
{
    FetchQueue queue;
    const auto list = Json::parse(json);

    if (!list || !list->isArray())
    {
        return queue;
    }

    for (const Json& o : list->array())
    {
        if (auto q = QueuedReader::read(o); q && queue.push(std::move(*q)))
        {
            continue;
        }

        if (dropped)
        {
            dropped->push_back(o.isObject() ? o["command"].asString() : std::string());
        }
    }

    return queue;
}

} // namespace updraft::agent
