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

    const auto parsed = Json::parse(text, err);

    if (!parsed)
    {
        return std::nullopt;
    }

    News news;

    if (!parsed->isObject())
    {
        return MessageRefusal::refuse(err, "expected an object");
    }

    if (!(*parsed)["topics"].isObject() || !Fields::topics((*parsed)["topics"], &news.topics))
    {
        return MessageRefusal::refuse(err, "bad topics"); // always there: any other answer is not news
    }

    if (!Fields::transports((*parsed)["offers"], &news.offers))
    {
        return MessageRefusal::refuse(err, "bad offers");
    }

    const Json& after = (*parsed)["after_ms"];
    const Json& over = (*parsed)["over"];

    if (!after.isNull() && (!after.integer() || *after.integer() < 0 || *after.integer() > 30000))
    {
        return MessageRefusal::refuse(err, "bad after_ms");
    }

    if (!over.isNull() && (!over.isString() || !Fields::plain(over.asString(), 1, 40)))
    {
        return MessageRefusal::refuse(err, "bad over");
    }

    news.after = std::chrono::milliseconds(after.asInt());
    news.over = over.asString();
    return news;
}

std::string News::dump() const
{
    Json object = Json::Object{};

    object.set("topics", Fields::of(topics));

    if (!offers.empty())
    {
        object.set("offers", Fields::of(offers));
    }

    if (after.count() > 0)
    {
        object.set("after_ms", std::int64_t(after.count()));
    }

    if (!over.empty())
    {
        object.set("over", over);
    }

    return object.dump();
}

} // namespace updraft::live
