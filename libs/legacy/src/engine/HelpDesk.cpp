#include "HelpDesk.h"

#include "OwnComputer.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/base/Time.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/State.h"
#include "updraft/model/HelpRequest.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/stuffit/Charset.h"

#include <algorithm>
#include <chrono>
#include <cstdio>

namespace updraft::legacy
{

using base::Text;

HelpDesk::HelpDesk(Common& common)
    : m_common(common)
{}

std::vector<FleetAdvice::Item> HelpDesk::attention() const
{
    constexpr double kNearlyFull = 0.9;

    if (!m_common.config.selfService.health)
    {
        return {};
    }

    std::vector<FleetAdvice::Item> out;

    for (const Host::Volume& v : m_common.host.volumes())
    {
        if (v.totalGb > 0 && v.usedGb >= v.totalGb * kNearlyFull)
        {
            out.push_back(
            {
                "Little space left on " + OwnComputer::reportedName(v.shown, m_common.host.charset()),
                "Remove what nobody needs, and empty the trash."
            });
        }
    }

    const auto& rules = m_common.state.advice.what.items;
    if (m_common.hasFleet())
    {
        out.insert(out.end(), rules.begin(), rules.end());
    }

    return out;
}

void HelpDesk::addHealth(Facts* out) const
{
    if (!m_common.config.selfService.health)
    {
        return;
    }

    const auto all = attention();
    for (const FleetAdvice::Item& i : all)
    {
        out->push_back({ "Needs attention", i.title + (i.text.empty() ? "" : ": " + i.text) });
    }

    if (m_common.hasFleet() && !m_common.state.advice.what.items.empty())
    {
        out->push_back({ "Your fleet's rules", "as of " + Common::when(*m_common.state.advice.at) });
    }

    for (const Host::Volume& v : m_common.host.volumes())
    {
        char size[64];

        std::snprintf(size, sizeof size, ", %.2f of %.2f GB used", v.usedGb, v.totalGb);
        out->push_back({ "Disk", OwnComputer::reportedName(v.shown, m_common.host.charset()) + size });
    }

    out->push_back(
        {
            "On since",
            Common::when(m_common.host.now() -
                         std::chrono::seconds(
                             m_common.host.uptimeSeconds()))
        }); // a time, as what a window shows may be from an hour ago
}

void HelpDesk::addHelp(Facts* out) const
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
    for (auto h = m_common.state.help.rbegin(); h != m_common.state.help.rend() && n++ < kShown; ++h)
    {
        out->push_back(
        {
            "Asked for help", Common::when(h->at) + ", " + HelpRequest::subjectText(h->subject) + ": " + word(h->state)
        });
    }
}

// Its number is worked out, as this client makes no random ones: from this computer, the time and the request before.
bool HelpDesk::askForHelp(const std::string& subject, const std::string& note, std::string* why)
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

    const auto since = m_common.host.now() - std::chrono::hours(24);

    const auto byAt = [&](const State::Help& h)
    {
        return h.at > since;
    };

    const auto today = std::count_if(m_common.state.help.begin(), m_common.state.help.end(), byAt);
    if (today >= HelpRequest::kPerDay)
    {
        return fail("Only " + std::to_string(HelpRequest::kPerDay) +
                    " requests a day can be sent. Ask again tomorrow.");
    }

    HelpRequest request;
    request.at = base::Time::toIso(m_common.host.now());
    request.subject = subject;
    request.note = Text::trimmed(Charset::toUtf8(note, m_common.host.charset()));
    request.id = base::Crypto::sha256Hex("updraft help request\n" + m_common.scopeId() + "\n" + request.at + "\n" +
                                         (m_common.state.help.empty() ? std::string() : m_common.state.help.back().id))
                     .substr(0, 24);
    const std::string problem = request.problem();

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

    State next = m_common.state;

    next.help.push_back({ request.id, m_common.host.now(), request.subject, {} });

    if (next.help.size() > State::kMaxHelp)
    {
        next.help.erase(next.help.begin());
    }

    next.report(base::Json()
                    .set("type", "help_request")
                    .set("machine", m_common.scopeId())
                    .set("request", request.toJson())
                    .dump());
    return m_common.save(std::move(next), why);
}

} // namespace updraft::legacy
