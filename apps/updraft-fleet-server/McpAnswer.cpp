#include "McpAnswer.h"

#include "McpTools.h"

#include <algorithm>

using updraft::base::Json;

namespace
{

constexpr int kCuts = 60;

}

Json McpAnswer::only(const Json& entry, const Json& fields)
{
    if (!entry.isObject() || fields.size() == 0)
    {
        return entry;
    }

    Json object = Json::Object{};

    for (const Json& f : fields.array())
    {
        if (entry.contains(f.asString()))
        {
            object.set(f.asString(), entry[f.asString()]);
        }
    }

    return object;
}

Json McpAnswer::page(Json answer, const std::string& list, const Json& a)
{
    const auto& all = answer[list].array();
    const std::size_t from = std::min(all.size(), std::size_t(a["offset"].asInt()));
    const std::size_t n = std::min(all.size() - from, std::size_t(a["limit"].asInt(McpTools::kUsualPage)));
    const auto total = std::int64_t(all.size());
    Json some = Json::Array{};

    for (std::size_t i = from; i < from + n; ++i)
    {
        some.push(only(all[i], a["fields"]));
    }

    return answer.set(list, std::move(some)).set("total_entries", total).set("offset", std::int64_t(from));
}

// About as long as it is when written.
std::size_t McpAnswer::weight(const Json& v)
{
    std::size_t n = 2;

    if (v.isString())
    {
        return n + v.asString().size();
    }

    for (const Json& one : v.array())
    {
        n += weight(one) + 1;
    }

    for (const auto& [name, one] : v.object())
    {
        n += name.size() + 4 + weight(one);
    }

    return v.isArray() || v.isObject() ? n : 8;
}

bool McpAnswer::cut(Json* value, std::size_t excess, const std::string& place, Json* what)
{
    const std::size_t mine = weight(*value);
    const std::size_t keep = mine > excess ? mine - excess : 0;

    if (value->isObject())
    {
        return cutObject(value, excess, place, what);
    }

    if (value->isArray() && value->size() > 0)
    {
        return cutArray(value, excess, keep, place, what);
    }

    return value->isString() && cutText(value, keep, place, what);
}

bool McpAnswer::cutObject(Json* object, std::size_t excess, const std::string& place, Json* what)
{
    const Json::Object::Entry* largest = nullptr;

    std::size_t most = 0;
    for (const auto& entry : object->object())
    {
        if (const std::size_t size = weight(entry.second); size > most)
        {
            most = size;
            largest = &entry;
        }
    }

    if (!largest)
    {
        return false;
    }

    const std::string name = largest->first;
    Json inside = largest->second;

    if (!cut(&inside, excess, place.empty() ? name : place + "." + name, what))
    {
        return false;
    }

    object->set(name, std::move(inside));
    return true;
}

bool McpAnswer::cutArray(Json* array, std::size_t excess, std::size_t keep, const std::string& place, Json* what)
{
    Json::Array kept;

    std::size_t used = 2;
    for (const Json& one : array->array())
    {
        used += weight(one) + 1;

        if (used > keep)
        {
            break;
        }

        kept.push_back(one);
    }

    if (kept.empty() && array->size() == 1)
    {
        // it is one large thing: some of that is better than nothing
        Json inside = (*array)[0];

        if (!cut(&inside, excess, place + "[0]", what))
        {
            return false;
        }

        *array = Json(Json::Array{ std::move(inside) });

        return true;
    }

    if (kept.empty())
    {
        kept.push_back((*array)[0]);
    }

    if (kept.size() == array->size())
    {
        return false;
    }

    *what = Json().set("where", place).set("given", std::int64_t(kept.size())).set("of", std::int64_t(array->size()));
    *array = std::move(kept);

    return true;
}

bool McpAnswer::cutText(Json* string, std::size_t keep, const std::string& place, Json* what)
{
    const std::string& text = string->asString();

    if (text.size() < 200)
    {
        return false;
    }

    std::size_t end = std::min(std::max<std::size_t>(keep, 100), text.size() - 1);

    while (end > 0 && (static_cast<unsigned char>(text[end]) & 0xC0) == 0x80)
    {
        --end; // not inside a character
    }

    *what = Json().set("where", place).set("given", std::int64_t(end)).set("of", std::int64_t(text.size()));
    *string = text.substr(0, end);

    return true;
}

Json McpAnswer::fit(Json answer, const std::string& list, const Json& arguments)
{
    if (!list.empty())
    {
        answer = page(std::move(answer), list, arguments);
    }

    Json left = Json::Object{}; // by place, as one may be cut twice

    for (int i = 0; i < kCuts; ++i)
    {
        const std::size_t now = answer.dump().size();

        if (now <= kMost)
        {
            break;
        }

        Json what;

        if (!cut(&answer, now - kMost + 200, {}, &what))
        {
            break;
        }

        const std::string where = what["where"].asString();

        if (left.contains(where))
        {
            what.set("of", left[where]["of"]);
        }

        left.set(where, std::move(what));
    }

    if (answer.dump().size() > kMost)
    {
        return Json()
            .set("too_large", true)
            .set("note",
                 "This is too large to tell at once. Ask for less, with limit and fields where the tool has them.");
    }

    if (!list.empty())
    {
        const std::int64_t end = answer["offset"].asInt() + std::int64_t(answer[list].size());
        if (end < answer["total_entries"].asInt())
        {
            answer.set("next_offset", end);
        }
    }

    // Pieces of output go on after the last one that is told.
    if (answer["chunks"].isArray() && left.contains("chunks"))
    {
        answer.set("next", answer["chunks"][answer["chunks"].size() - 1]["seq"]).set("more", true);
    }

    if (answer["entries"].isArray() && left.contains("entries"))
    {
        answer.set("next", answer["entries"][answer["entries"].size() - 1]["id"]).set("more", true);
    }

    if (left.size() == 0)
    {
        return answer;
    }

    Json said = Json::Array{};

    for (const auto& [where, what] : left.object())
    {
        said.push(what);
    }

    return answer.set("shortened", std::move(said));
}
