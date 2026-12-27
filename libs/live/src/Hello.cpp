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

    auto o = Json::parse(text, err);

    if (!o)
    {
        return std::nullopt;
    }

    Hello h;

    if (!o->isObject())
    {
        return MessageRefusal::refuse(err, "expected an object");
    }

    if (!Fields::topics((*o)["topics"], &h.topics))
    {
        return MessageRefusal::refuse(err, "bad topics");
    }

    if (!Fields::transports((*o)["transports"], &h.transports))
    {
        return MessageRefusal::refuse(err, "bad transports");
    }

    h.fields = std::move(*o);
    return h;
}

std::string Hello::dump() const
{
    Json o = fields.isObject() ? fields : Json(Json::Object{});
    return o.set("topics", Fields::of(topics)).set("transports", Fields::of(transports)).dump();
}

} // namespace updraft::live
