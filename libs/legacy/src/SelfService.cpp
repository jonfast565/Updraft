// The engine's part for whoever sits at the computer: how it is, and asking for help.
#include "updraft/legacy/Engine.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/legacy/Charset.h"
#include "updraft/model/HelpRequest.h"

#include <algorithm>
#include <cstdio>

namespace updraft::legacy
{

using base::Text;

std::vector<FleetAdvice::Item> Engine::attention() const
{
    constexpr double kNearlyFull = 0.9;

    if (!m_config.selfService.health)
    {
        return {};
    }

    std::vector<FleetAdvice::Item> out;

    for (const Host::Volume& v : m_host.volumes())
    {
        if (v.totalGb > 0 && v.usedGb >= v.totalGb * kNearlyFull)
        {
            out.push_back(
            {
                "Little space left on " + reportedName(v.shown, m_host.charset()),
                "Remove what nobody needs, and empty the trash."
            });
        }
    }

    const auto& rules = m_state.advice.what.items;
    if (hasFleet())
    {
        out.insert(out.end(), rules.begin(), rules.end());
    }

    return out;
}

void Engine::addHealth(Facts* out) const
{
    if (!m_config.selfService.health)
    {
        return;
    }

    const auto all = attention();
    for (const FleetAdvice::Item& i : all)
    {
        out->push_back({ "Needs attention", i.title + (i.text.empty() ? "" : ": " + i.text) });
    }

    if (hasFleet() && !m_state.advice.what.items.empty())
    {
        out->push_back({ "Your fleet's rules", "as of " + when(*m_state.advice.at) });
    }

    for (const Host::Volume& v : m_host.volumes())
    {
        char size[64];
        std::snprintf(size, sizeof size, ", %.2f of %.2f GB used", v.usedGb, v.totalGb);
        out->push_back({ "Disk", reportedName(v.shown, m_host.charset()) + size });
    }

    out->push_back(
        {
            "On since",
            when(m_host.now() - std::chrono::seconds(
                                    m_host.uptimeSeconds()))
        }); // a time, as what a window shows may be from an hour ago
}

void Engine::addHelp(Facts* out) const
{
    if (!asksForHelp())
    {
        return;
    }

    constexpr std::size_t kShown = 5;
    const auto word = [](const std::string& state)
    {
        return state.empty() ? "waits to be sent" : state == "taken" ? "somebody looks at it" : state;
    };

    std::size_t n = 0;
    for (auto h = m_state.help.rbegin(); h != m_state.help.rend() && n++ < kShown; ++h)
    {
        out->push_back(
            { "Asked for help", when(h->at) + ", " + HelpRequest::subjectText(h->subject) + ": " + word(h->state) });
    }
}

// Its number is worked out, as this client makes no random ones: from this computer, the time and the request before.
bool Engine::askForHelp(const std::string& subject, const std::string& note, std::string* why)
{
    const auto fail = [why](const std::string& m)
    {
        *why = m;
        return false;
    };

    if (!asksForHelp())
    {
        return fail("Asking for help is turned off on this computer");
    }

    const auto since = m_host.now() - std::chrono::hours(24);
    const auto today = std::count_if(m_state.help.begin(), m_state.help.end(),
                                     [&](const State::Help& h)
                                     {
                                         return h.at > since;
                                     });
    if (today >= HelpRequest::kPerDay)
    {
        return fail("Only " + std::to_string(HelpRequest::kPerDay) +
                    " requests a day can be sent. Ask again tomorrow.");
    }

    HelpRequest r;
    r.at = base::Time::toIso(m_host.now());
    r.subject = subject;
    r.note = Text::trimmed(Charset::toUtf8(note, m_host.charset()));
    r.id = base::Crypto::sha256Hex("updraft help request\n" + scopeId() + "\n" + r.at + "\n" +
                                   (m_state.help.empty() ? std::string() : m_state.help.back().id))
               .substr(0, 24);
    const std::string problem = r.problem();

    if (problem == "note-missing")
    {
        return fail("Say in a few words what it is about");
    }

    if (problem == "note")
    {
        return fail(SoftwareOffer::text("note"));
    }

    if (!problem.empty())
    {
        return fail("Not a subject: " + subject);
    }

    State next = m_state;
    next.help.push_back({ r.id, m_host.now(), r.subject, {} });

    if (next.help.size() > State::kMaxHelp)
    {
        next.help.erase(next.help.begin());
    }

    next.report(base::Json().set("type", "help_request").set("machine", scopeId()).set("request", r.toJson()).dump());
    return save(std::move(next), why);
}

} // namespace updraft::legacy
