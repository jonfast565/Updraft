#include "updraft/osv/Record.h"

#include "Reader.h"
#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::osv
{

using base::Json;

bool Record::validId(std::string_view s)
{
    const auto ok = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               std::string_view(":_.-").find(c) != std::string_view::npos;
    };

    return !s.empty() && s.size() <= 100 && std::ranges::all_of(s, ok);
}

std::optional<Record> Record::fromJson(const Json& o, std::string* why)
{
    const Reader read(why);

    const auto refuse = [&](const std::string& m)
    {
        read.fail(m);
        return std::optional<Record>();
    };

    if (!o.isObject() || !validId(o["id"].asString()))
    {
        return refuse("not an OSV record: it has no valid id");
    }

    Record record;
    record.id = o["id"].asString();
    record.modified = o["modified"].asString();

    if (!base::Time::parseIso(record.modified))
    {
        return refuse(record.id + ": modified must be a time");
    }

    record.withdrawn = !o["withdrawn"].isNull();

    if (!read.list(o["affected"], "affected"))
    {
        return std::nullopt;
    }

    for (const Json& a : o["affected"].array())
    {
        record.affected.emplace_back();

        if (read.affected(a, &record.affected.back()))
        {
            continue;
        }

        if (why)
        {
            *why = record.id + ": " + *why;
        }

        return std::nullopt;
    }

    return record;
}

std::optional<std::vector<Record>> Record::parse(std::string_view text, std::string* why)
{
    std::string reason;
    const auto doc = Json::parse(text);
    std::vector<Record> out;

    if (!doc)
    {
        if (why)
        {
            *why = "not JSON";
        }

        return std::nullopt;
    }

    const std::vector<Json> one{ *doc };
    for (const Json& o : doc->isArray() ? doc->array() : one)
    {
        auto read = fromJson(o, &reason);

        if (!read && why)
        {
            *why = reason;
        }

        if (!read)
        {
            return std::nullopt;
        }

        out.push_back(std::move(*read));
    }

    return out;
}

} // namespace updraft::osv
