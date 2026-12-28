#include "updraft/rollout/PlanCodec.h"

#include "Reader.h"
#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/rollout/ApprovedRing.h"
#include "updraft/rollout/Event.h"
#include "updraft/rollout/Plan.h"
#include "updraft/rollout/Ring.h"
#include "updraft/rollout/RingTarget.h"
#include "Writer.h"

#include <cctype>

namespace updraft::rollout
{

using base::Json;
using base::Text;
using base::Time;

// "4h", "30m", "2d" or plain minutes.
std::optional<int> PlanCodec::minutesOf(std::string s)
{
    int unit = 1;

    if (!s.empty() && !std::isdigit(static_cast<unsigned char>(s.back())))
    {
        unit = s.back() == 'm' ? 1 : s.back() == 'h' ? 60 : s.back() == 'd' ? 24 * 60 : 0;
        s.pop_back();
    }

    std::int64_t n = 0;

    const auto matches = [](char c)
    {
        return std::isdigit(static_cast<unsigned char>(c));
    };

    const bool digits = !s.empty() && std::ranges::all_of(s, matches);
    if (!unit || !digits || !Text::toInt64(s, &n) || n > Plan::kMaxSoakMinutes)
    {
        return std::nullopt;
    }

    return n * unit > Plan::kMaxSoakMinutes ? std::nullopt : std::optional<int>(int(n * unit));
}

std::optional<int> PlanCodec::numberOf(std::string s, bool percent)
{
    if (percent && !s.empty() && s.back() == '%')
    {
        s.pop_back();
    }

    std::int64_t n = 0;

    const auto matches = [](char c)
    {
        return std::isdigit(static_cast<unsigned char>(c));
    };

    const bool digits = !s.empty() && s.size() <= 6 && std::ranges::all_of(s, matches);

    return digits && Text::toInt64(s, &n) ? std::optional<int>(int(n)) : std::nullopt;
}

bool PlanCodec::ringOption(const std::string& part, Ring* r)
{
    const std::size_t eq = part.find('=');
    const std::string key = part.substr(0, eq);
    const std::string value = eq == std::string::npos ? std::string() : part.substr(eq + 1);
    const auto n = key == "soak" ? minutesOf(value) : numberOf(value, key == "max-failures");
    int* into = key == "soak"           ? &r->soakMinutes
                : key == "max-failures" ? &r->guard.maxFailurePercent
                : key == "min-results"  ? &r->guard.minResults
                                        : nullptr;

    if (!into || !n)
    {
        return false;
    }

    *into = *n;

    return true;
}

bool PlanCodec::ringTarget(const std::string& s, RingTarget* t)
{
    if (s == "everyone")
    {
        t->percent = 100;
        return true;
    }

    if (s.rfind("group:", 0) == 0)
    {
        t->groups = Text::split(s.substr(6), '+');

        const auto matches = [](const std::string& g)
        {
            return g.empty();
        };

        return std::ranges::none_of(t->groups, matches);
    }

    const auto n = !s.empty() && s.back() == '%' ? numberOf(s, true) : std::nullopt;

    t->percent = n.value_or(0);
    return n.has_value() && *n > 0;
}

std::string PlanCodec::encode(const Plan& p)
{
    Json rings = Json::Array{};
    Json records = Json::Array{};
    Json events = Json::Array{};

    for (const Ring& r : p.rings)
    {
        rings.push(Writer::ring(r));
    }

    for (const ApprovedRing& r : p.approvedRings)
    {
        records.push(Writer::record(r, p.version.has_value()));
    }

    for (const Event& e : p.events)
    {
        events.push(Json().set("at", Time::toIso(e.at)).set("text", e.text));
    }

    Json json;

    json.set("format", kFormat)
        .set("id", p.id)
        .set("name", p.name)
        .set("server", p.server)
        .set("revision", p.revision)
        .set("created", Time::toIso(p.created))
        .set("change", Writer::change(p))
        .set("rings", std::move(rings))
        .set("signed", std::move(records))
        .set("events", std::move(events));

    if (p.halt)
    {
        json.set("halt",
                 Json().set("at", Time::toIso(p.halt->at)).set("ring", p.halt->ring + 1).set("reason", p.halt->reason));
    }

    if (p.finished)
    {
        json.set("finished", Time::toIso(*p.finished));
    }

    return json.dump(2) + "\n";
}

std::optional<Plan> PlanCodec::decode(std::string_view text, std::string* why)
{
    Reader reader;
    Plan plan;
    std::string bad;
    const auto doc = text.size() > kMaxBytes ? std::nullopt : Json::parse(text, &bad);

    if (!doc)
    {
        reader.why = text.size() > kMaxBytes ? "the plan is too large" : "not valid JSON: " + bad;
    }

    if (doc && reader.plan(*doc, &plan))
    {
        return plan;
    }

    if (why)
    {
        *why = reader.why;
    }

    return std::nullopt;
}

std::optional<Ring> PlanCodec::ringFromText(std::string_view text, std::string* why)
{
    const std::vector<std::string> parts = Text::split(text, ',');
    Ring ring;
    bool ok = ringTarget(parts.front(), &ring.target);

    for (std::size_t i = 1; ok && i < parts.size(); ++i)
    {
        ok = ringOption(parts[i], &ring);
    }

    if (ok)
    {
        return ring;
    }

    if (why)
    {
        *why = "'" + std::string(text) +
               "' is not a ring: write 5%, everyone or group:lab+qa, then ,soak=4h ,max-failures=10% ,min-results=3";
    }

    return std::nullopt;
}

std::string PlanCodec::ringToText(const Ring& r)
{
    const std::string who = !r.target.groups.empty() ? "group:" + Text::join(r.target.groups, "+")
                            : r.target.everyone()    ? "everyone"
                                                     : r.target.text();
    const bool hours = r.soakMinutes > 0 && r.soakMinutes % 60 == 0;

    return who + ",soak=" + std::to_string(hours ? r.soakMinutes / 60 : r.soakMinutes) + (hours ? "h" : "m") +
           ",max-failures=" + std::to_string(r.guard.maxFailurePercent) +
           "%,min-results=" + std::to_string(r.guard.minResults);
}

} // namespace updraft::rollout
