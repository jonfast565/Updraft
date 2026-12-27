#include "CommandsReader.h"

#include "updraft/base/Json.h"
#include "updraft/fleet/CommandCodec.h"
#include "updraft/legacy/State.h"

namespace updraft::legacy
{

base::Json CommandsReader::write(const State::Commands& c)
{
    base::Json open = base::Json::Array{};

    for (const std::string& id : c.open)
    {
        open.push(id);
    }

    return base::Json()
        .set("used", fleet::SerialsJson::of(c.used))
        .set("used_cosigned", fleet::SerialsJson::of(c.usedByTwo))
        .set("open", std::move(open))
        .set("last", c.last)
        .set("replacing", c.replacing)
        .set("replacing_with", c.replacingWith);
}

std::optional<State::Commands> CommandsReader::read(const base::Json& o)
{
    const auto used = fleet::SerialsJson::read(o["used"]);
    const auto byTwoPeople = fleet::SerialsJson::read(o["used_cosigned"]);

    if (!used || !byTwoPeople)
    {
        return std::nullopt;
    }

    State::Commands commands
    {
        *used,
        *byTwoPeople,
        {},
        o["last"].asString(),
        o["replacing"].asString(),
        o["replacing_with"].asString()
    };

    for (const base::Json& id : o["open"].array())
    {
        if (fleet::CommandCodec::validId(id.asString()))
        {
            commands.open.push_back(id.asString());
        }
    }

    return commands;
}

} // namespace updraft::legacy
