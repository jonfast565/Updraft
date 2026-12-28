#include "updraft/model/SystemReport.h"

#include "Kind.h"
#include "ReportTables.h"
#include "updraft/base/Text.h"
#include "updraft/model/SystemWords.h"

namespace updraft
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

// "22/tcp" is none.
bool SystemReport::isPath(const std::string& word)
{
    const std::size_t cut = word.find_first_of("/\\");

    return cut != std::string::npos && !Text::contains(word, "/tcp") && !Text::contains(word, "/udp");
}

// One line of text without paths; what a tool said may hold anything.
std::string SystemReport::oneLine(const std::string& s)
{
    std::string out = Text::sanitizeUtf8(s);

    for (char& c : out)
    {
        if (static_cast<unsigned char>(c) < 0x20 || c == 0x7f)
        {
            c = ' ';
        }
    }

    auto words = Text::split(out, ' ');

    for (std::string& w : words)
    {
        if (isPath(w))
        {
            w = "...";
        }
    }

    return Text::leftUtf16(Text::trimmed(Text::join(words, " ")), SystemReport::kMostWhy);
}

bool SystemReport::validId(std::string_view id)
{
    const Kind* list = ReportTables::listOf(id);

    return list ? SystemItems::validName(id.substr(list->prefix.size())) : ReportTables::readyOf(id) != nullptr;
}

bool SystemReport::tells(std::string_view what)
{
    return what == "put-back" || what == "taken-back" || what == "given-back" || what == "undone";
}

std::string SystemReport::pathOf(std::string_view id)
{
    const Kind* kind = ReportTables::listOf(id);

    if (!kind)
    {
        kind = ReportTables::readyOf(id);
    }

    return kind ? std::string(kind->path) : std::string();
}

SystemReport::States SystemReport::below(const States& all, std::string_view path)
{
    States out;

    for (const auto& [id, s] : all)
    {
        if (pathOf(id) == path)
        {
            out.emplace(id, s);
        }
    }

    return out;
}

Json SystemReport::toJson(const States& states)
{
    Json all = Json::Object{};

    for (const auto& [id, s] : states)
    {
        if (!validId(id))
        {
            continue;
        }

        Json one = Json().set("state", SystemState::word(s.is));

        if (const std::string why = oneLine(s.why); !why.empty())
        {
            one.set("why", why);
        }

        all.set(id, std::move(one));
    }

    return all;
}

std::optional<SystemReport::States> SystemReport::statesFrom(const Json& j)
{
    if (!j.isObject() || j.size() > kMostStates)
    {
        return std::nullopt;
    }

    States out;

    for (const auto& [id, one] : j.object())
    {
        const auto is = SystemState::of(one["state"].asString());
        const std::string& why = one["why"].asString();

        if (!validId(id) || !is || (!one["why"].isNull() && !one["why"].isString()) || oneLine(why) != why)
        {
            return std::nullopt;
        }

        out[id] = { *is, why };
    }

    return out;
}

Json SystemReport::toJson() const
{
    Json list = Json::Array{};

    for (const Event& e : events)
    {
        if (validId(e.id) && tells(e.what) && list.size() < kMostEvents)
        {
            list.push(Json().set("id", e.id).set("what", e.what).set("why", oneLine(e.why)));
        }
    }

    return Json().set("at", at).set("states", toJson(states)).set("events", std::move(list));
}

std::optional<SystemReport> SystemReport::read(const Json& j)
{
    auto states = statesFrom(j["states"]);

    if (!states || !j["at"].isString() || j["at"].asString().size() > 40 || !j["events"].isArray() ||
        j["events"].size() > kMostEvents)
    {
        return std::nullopt;
    }

    SystemReport report
    {
        j["at"].asString(),
        std::move(*states),
        {}
    };

    for (const Json& e : j["events"].array())
    {
        Event one
        {
            e["id"].asString(),
            e["what"].asString(),
            e["why"].asString()
        };

        if (!validId(one.id) || !tells(one.what) || oneLine(one.why) != one.why)
        {
            return std::nullopt;
        }

        report.events.push_back(std::move(one));
    }

    return report;
}

std::map<std::string, Json> SystemReport::facts() const
{
    std::map<std::string, Json> out;
    int differing = 0;
    bool sure = true;

    for (const auto& [id, s] : states)
    {
        differing += SystemWords::wrong(s.is);
        sure = sure && s.is != Is::Unknown;
        out["setting." + Text::replaceAll(id, ":", ".") + ".state"] = SystemState::word(s.is);
    }

    out["kept.differing"] = sure ? Json(differing) : Json("unknown");
    return out;
}

} // namespace updraft
