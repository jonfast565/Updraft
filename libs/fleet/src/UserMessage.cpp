#include "updraft/fleet/UserMessage.h"

#include "updraft/base/Text.h"
#include "Words.h"

namespace updraft::fleet
{

using base::Json;

std::string UserMessage::titleProblem(std::string_view title)
{
    return Words::problem(title, kMaxTitle, false, "The title");
}

std::string UserMessage::textProblem(std::string_view text)
{
    return Words::problem(text, kMaxText, true, "The message");
}

bool UserMessage::read(const Json& o, UserMessage* out, std::string* why)
{
    const auto refuse = [why](std::string text)
    {
        if (why)
        {
            *why = std::move(text);
        }

        return false;
    };

    if (!o.isObject())
    {
        return refuse("message must be an object");
    }

    for (const auto& [key, v] : o.object())
    {
        if (key != "title" && key != "text" && key != "urgent")
        {
            return refuse("message: unknown field " + key);
        }
    }

    if (!o["title"].isString() || !o["text"].isString() || (o.contains("urgent") && !o["urgent"].isBool()))
    {
        return refuse("message needs a title and a text");
    }

    UserMessage message{ o["title"].asString(), o["text"].asString(), o["urgent"].asBool(false) };

    if (std::string bad = titleProblem(message.title); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    if (std::string bad = textProblem(message.text); !bad.empty())
    {
        return refuse(std::move(bad));
    }

    *out = std::move(message);

    return true;
}

Json UserMessage::toJson(const UserMessage& m)
{
    Json json = Json().set("title", m.title).set("text", m.text);

    if (m.urgent)
    {
        json.set("urgent", true);
    }

    return json;
}

} // namespace updraft::fleet
