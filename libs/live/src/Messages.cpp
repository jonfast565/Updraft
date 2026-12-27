#include "updraft/live/Messages.h"

#include <algorithm>
#include <utility>

namespace updraft::live
{

using base::Json;

namespace
{

class Fields
{
public:
    static bool topics(const Json& v, Topics* out)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isObject() || v.object().size() > Hello::kMaxTopics)
        {
            return false;
        }

        for (const auto& [name, version] : v.object())
        {
            if (!plain(name, 1, 100) || !version.isString() || !plain(version.asString(), 0, 80))
            {
                return false;
            }

            out->emplace(name, version.asString());
        }

        return true;
    }

    // Names it does not know are left out: a newer other side may have more.
    static bool transports(const Json& v, std::vector<Transport>* out)
    {
        if (v.isNull())
        {
            return true;
        }

        if (!v.isArray() || v.size() > 10)
        {
            return false;
        }

        for (const Json& n : v.array())
        {
            if (!n.isString())
            {
                return false;
            }

            if (const auto t = Transports::fromName(n.asString());
                t && std::find(out->begin(), out->end(), *t) == out->end())
            {
                out->push_back(*t);
            }
        }

        return true;
    }

    static Json of(const Topics& t)
    {
        Json o = Json::Object{};

        for (const auto& [name, version] : t)
        {
            o.set(name, version);
        }

        return o;
    }

    static Json of(const std::vector<Transport>& t)
    {
        Json a = Json::Array{};

        for (const Transport one : t)
        {
            a.push(Transports::name(one));
        }

        return a;
    }

    static bool plain(std::string_view s, std::size_t min, std::size_t max)
    {
        return s.size() >= min && s.size() <= max &&
               std::all_of(s.begin(), s.end(),
                           [](char c)
                           {
                               return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
                                      std::string_view("-_.:").find(c) != std::string_view::npos;
                           });
    }
};

std::nullopt_t refuse(std::string* err, const char* why)
{
    if (err)
    {
        *err = why;
    }

    return std::nullopt;
}

} // namespace

const std::vector<Transport>& Transports::all()
{
    static const std::vector<Transport> a = { Transport::WebSocket, Transport::Events, Transport::Poll };
    return a;
}

const char* Transports::name(Transport t)
{
    return t == Transport::WebSocket ? "websocket" : t == Transport::Events ? "sse" : "poll";
}

std::optional<Transport> Transports::fromName(std::string_view name)
{
    for (const Transport t : all())
    {
        if (name == Transports::name(t))
        {
            return t;
        }
    }

    return std::nullopt;
}

std::optional<Hello> Hello::parse(std::string_view text, std::string* err)
{
    if (text.size() > kMaxBytes)
    {
        return refuse(err, "too long");
    }

    auto o = Json::parse(text, err);

    if (!o)
    {
        return std::nullopt;
    }

    Hello h;

    if (!o->isObject())
    {
        return refuse(err, "expected an object");
    }

    if (!Fields::topics((*o)["topics"], &h.topics))
    {
        return refuse(err, "bad topics");
    }

    if (!Fields::transports((*o)["transports"], &h.transports))
    {
        return refuse(err, "bad transports");
    }

    h.fields = std::move(*o);
    return h;
}

std::string Hello::dump() const
{
    Json o = fields.isObject() ? fields : Json(Json::Object{});
    return o.set("topics", Fields::of(topics)).set("transports", Fields::of(transports)).dump();
}

std::optional<News> News::parse(std::string_view text, std::string* err)
{
    if (text.size() > kMaxBytes)
    {
        return refuse(err, "too long");
    }

    const auto o = Json::parse(text, err);

    if (!o)
    {
        return std::nullopt;
    }

    News n;

    if (!o->isObject())
    {
        return refuse(err, "expected an object");
    }

    if (!(*o)["topics"].isObject() || !Fields::topics((*o)["topics"], &n.topics))
    {
        return refuse(err, "bad topics"); // always there: any other answer is not news
    }

    if (!Fields::transports((*o)["offers"], &n.offers))
    {
        return refuse(err, "bad offers");
    }

    const Json &after = (*o)["after_ms"], &over = (*o)["over"];

    if (!after.isNull() && (!after.integer() || *after.integer() < 0 || *after.integer() > 30000))
    {
        return refuse(err, "bad after_ms");
    }

    if (!over.isNull() && (!over.isString() || !Fields::plain(over.asString(), 1, 40)))
    {
        return refuse(err, "bad over");
    }

    n.after = std::chrono::milliseconds(after.asInt());
    n.over = over.asString();
    return n;
}

std::string News::dump() const
{
    Json o = Json::Object{};
    o.set("topics", Fields::of(topics));

    if (!offers.empty())
    {
        o.set("offers", Fields::of(offers));
    }

    if (after.count() > 0)
    {
        o.set("after_ms", std::int64_t(after.count()));
    }

    if (!over.empty())
    {
        o.set("over", over);
    }

    return o.dump();
}

bool EventReader::feed(std::string_view bytes, std::vector<std::string>* events)
{
    while (!bytes.empty())
    {
        const std::size_t end = bytes.find('\n');
        m_line.append(bytes.substr(0, end));

        if (m_line.size() + m_data.size() > m_most)
        {
            return false;
        }

        if (end == std::string_view::npos)
        {
            return true;
        }

        bytes.remove_prefix(end + 1);

        if (m_line.ends_with('\r'))
        {
            m_line.pop_back();
        }

        line(std::exchange(m_line, {}), events);
    }

    return true;
}

void EventReader::line(std::string_view l, std::vector<std::string>* events)
{
    if (l.empty())
    {
        if (std::exchange(m_any, false))
        {
            events->push_back(std::exchange(m_data, {}));
        }

        return;
    }

    if (!l.starts_with("data:"))
    {
        return;
    }

    l.remove_prefix(l.starts_with("data: ") ? 6 : 5);

    if (std::exchange(m_any, true))
    {
        m_data += '\n';
    }

    m_data += l;
}

} // namespace updraft::live
