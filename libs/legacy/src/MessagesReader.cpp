#include "MessagesReader.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

base::Json MessagesReader::write(const std::vector<State::Message>& all)
{
    base::Json out = base::Json::Array{};

    for (const State::Message& m : all)
    {
        out.push(base::Json()
                     .set("id", m.id)
                     .set("by", m.by)
                     .set("title", m.title)
                     .set("text", m.text)
                     .set("expires", base::Time::toIso(m.expires)));
    }

    return out;
}

std::vector<State::Message> MessagesReader::read(const base::Json& all)
{
    std::vector<State::Message> out;

    for (const base::Json& o : all.array())
    {
        const auto expires = base::Time::parseIso(o["expires"].asString());
        if (expires && fleet::CommandCodec::validId(o["id"].asString()) && out.size() < State::kMaxMessages)
        {
            out.push_back(
                { o["id"].asString(), o["by"].asString(), o["title"].asString(), o["text"].asString(), *expires });
        }
    }

    return out;
}

} // namespace updraft::legacy
