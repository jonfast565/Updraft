#include "SelfServiceReader.h"

#include "updraft/base/Json.h"
#include "updraft/legacy/State.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/HelpState.h"

namespace updraft::legacy
{

void SelfServiceReader::write(const State& s, base::Json* o)
{
    if (s.advice.at)
    {
        o->set("advice", base::Json().set("at", base::Time::toIso(*s.advice.at)).set("items", s.advice.what.toJson()));
    }

    base::Json all = base::Json::Array{};

    for (const State::Help& h : s.help)
    {
        all.push(base::Json()
                     .set("id", h.id)
                     .set("at", base::Time::toIso(h.at))
                     .set("subject", h.subject)
                     .set("state", h.state));
    }

    if (!s.help.empty())
    {
        o->set("help", std::move(all));
    }
}

void SelfServiceReader::read(const base::Json& o, State* s)
{
    const auto advised = base::Time::parseIso(o["advice"]["at"].asString());
    if (const auto items = FleetAdvice::read(o["advice"]["items"]); items && advised)
    {
        s->advice = { *items, advised };
    }

    for (const base::Json& h : o["help"].array())
    {
        const auto at = base::Time::parseIso(h["at"].asString());
        const std::string state = h["state"].asString();
        const bool good = at && HelpRequest::validId(h["id"].asString()) &&
                          !HelpRequest::subjectText(h["subject"].asString()).empty() &&
                          (state.empty() || HelpState::stateOf(state));
        if (good && s->help.size() < State::kMaxHelp)
        {
            s->help.push_back({ h["id"].asString(), *at, h["subject"].asString(), state });
        }
    }
}

} // namespace updraft::legacy
