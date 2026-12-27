#include "updraft/model/HelpState.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/HelpRequest.h"

namespace updraft
{

using base::Json;
using base::Time;

const char* HelpState::name(State s)
{
    return s == State::Sent ? "sent" : s == State::Taken ? "taken" : "closed";
}

std::optional<HelpState::State> HelpState::stateOf(std::string_view text)
{
    for (const State s : { State::Sent, State::Taken, State::Closed })
    {
        if (text == name(s))
        {
            return s;
        }
    }

    return std::nullopt;
}

Json HelpState::toJson() const
{
    return Json().set("id", id).set("state", name(state)).set("at", at);
}

std::optional<std::vector<HelpState>> HelpState::read(const Json& list)
{
    if (!list.isArray() || list.size() > kMost)
    {
        return std::nullopt;
    }

    std::vector<HelpState> out;

    for (const Json& j : list.array())
    {
        const auto state = stateOf(j["state"].asString());

        if (!state || !HelpRequest::validId(j["id"].asString()) || !Time::parseIso(j["at"].asString()))
        {
            return std::nullopt;
        }

        out.push_back({ j["id"].asString(), *state, j["at"].asString() });
    }

    return out;
}

std::string HelpState::seen(const Json& list)
{
    return list.size() == 0 ? std::string() : base::Crypto::sha256Hex(list.dump()).substr(0, 16);
}

} // namespace updraft
