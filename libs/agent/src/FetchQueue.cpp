#include "updraft/agent/FetchQueue.h"

#include "QueuedReader.h"
#include "updraft/agent/QueuedFetch.h"
#include "updraft/base/Json.h"

#include <algorithm>
#include <iterator>

namespace updraft::agent
{

using base::Json;

bool FetchQueue::holds(std::string_view command) const
{
    const auto hasCommand = [&](const QueuedFetch& q)
    {
        return q.command == command;
    };

    return std::ranges::any_of(m_waiting, hasCommand);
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
    const auto matches = [](const QueuedFetch& q)
    {
        return !q.held;
    };

    const auto it = std::ranges::find_if(m_waiting, matches);

    if (it == m_waiting.end())
    {
        return std::nullopt;
    }

    QueuedFetch fetch = std::move(*it);

    m_waiting.erase(it);
    return fetch;
}

QueuedFetch* FetchQueue::find(std::string_view command)
{
    const auto hasCommand = [&](const QueuedFetch& q)
    {
        return q.command == command;
    };

    const auto it = std::ranges::find_if(m_waiting, hasCommand);

    return it == m_waiting.end() ? nullptr : &*it;
}

bool FetchQueue::remove(std::string_view command)
{
    const auto hasCommand = [&](const QueuedFetch& q)
    {
        return q.command == command;
    };

    return std::erase_if(m_waiting, hasCommand) > 0;
}

bool FetchQueue::hold(std::string_view command, bool held)
{
    QueuedFetch* fetch = find(command);

    if (fetch)
    {
        fetch->held = held;
    }

    return fetch != nullptr;
}

bool FetchQueue::held(std::string_view command) const
{
    const auto matches = [&](const QueuedFetch& q)
    {
        return q.command == command && q.held;
    };

    return std::ranges::any_of(m_waiting, matches);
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
        Json json;

        json.set("command", q.command)
            .set("name", q.fetch.name)
            .set("url", q.fetch.url)
            .set("sha256", q.fetch.sha256)
            .set("size", q.fetch.size)
            .set("seq", q.seq);
        list.push(json);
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
        if (auto content = QueuedReader::read(o); content && queue.push(std::move(*content)))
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
