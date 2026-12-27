#include "updraft/client/ReceivedMessage.h"

#include "updraft/base/Text.h"

namespace updraft::client
{

using base::Json;

std::vector<ReceivedMessage> ReceivedMessage::read(const Json& list)
{
    std::vector<ReceivedMessage> out;

    for (const Json& o : list.array())
    {
        ReceivedMessage message
        {
            o["id"].asString(),
            base::Text::trimmed(o["by"].asString()),
            {},
            base::Time::parseIso(o["sent"].asString()).value_or(base::TimePoint{})
        };

        std::string why;
        const Json said =
            Json().set("title", o["title"]).set("text", o["text"]).set("urgent", o["urgent"].asBool(false));
        if (!message.id.empty() && fleet::UserMessage::read(said, &message.message, &why))
        {
            out.push_back(std::move(message));
        }
    }

    return out;
}

} // namespace updraft::client
