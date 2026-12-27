#include "updraft/live/News.h"

#include "Fields.h"
#include "MessageRefusal.h"

namespace updraft::live
{

using base::Json;

std::optional<News> News::parse(std::string_view text, std::string* err)
{
    if (text.size() > kMaxBytes)
    {
        return MessageRefusal::refuse(err, "too long");
    }

    const auto o = Json::parse(text, err);

    if (!o)
    {
        return std::nullopt;
    }

    News n;

    if (!o->isObject())
    {
        return MessageRefusal::refuse(err, "expected an object");
    }

    if (!(*o)["topics"].isObject() || !Fields::topics((*o)["topics"], &n.topics))
    {
        return MessageRefusal::refuse(err, "bad topics"); // always there: any other answer is not news
    }

    if (!Fields::transports((*o)["offers"], &n.offers))
    {
        return MessageRefusal::refuse(err, "bad offers");
    }

    const Json& after = (*o)["after_ms"];
    const Json& over = (*o)["over"];

    if (!after.isNull() && (!after.integer() || *after.integer() < 0 || *after.integer() > 30000))
    {
        return MessageRefusal::refuse(err, "bad after_ms");
    }

    if (!over.isNull() && (!over.isString() || !Fields::plain(over.asString(), 1, 40)))
    {
        return MessageRefusal::refuse(err, "bad over");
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

} // namespace updraft::live
