#include "updraft/live/Hello.h"

#include "Fields.h"
#include "MessageRefusal.h"

namespace updraft::live
{

using base::Json;

std::optional<Hello> Hello::parse(std::string_view text, std::string* err)
{
    if (text.size() > kMaxBytes)
    {
        return MessageRefusal::refuse(err, "too long");
    }

    auto parsed = Json::parse(text, err);

    if (!parsed)
    {
        return std::nullopt;
    }

    Hello hello;

    if (!parsed->isObject())
    {
        return MessageRefusal::refuse(err, "expected an object");
    }

    if (!Fields::topics((*parsed)["topics"], &hello.topics))
    {
        return MessageRefusal::refuse(err, "bad topics");
    }

    if (!Fields::transports((*parsed)["transports"], &hello.transports))
    {
        return MessageRefusal::refuse(err, "bad transports");
    }

    hello.fields = std::move(*parsed);
    return hello;
}

std::string Hello::dump() const
{
    Json json = fields.isObject() ? fields : Json(Json::Object{});

    return json.set("topics", Fields::of(topics)).set("transports", Fields::of(transports)).dump();
}

} // namespace updraft::live
