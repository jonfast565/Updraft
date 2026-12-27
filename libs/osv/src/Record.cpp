#include "updraft/osv/Record.h"

#include "updraft/base/Time.h"

#include <algorithm>

namespace updraft::osv
{

using base::Json;

namespace
{

class Reader
{
public:
    explicit Reader(std::string* why)
        : m_why(why)
    {}

    bool affected(const Json& o, Record::Affected* a) const
    {
        if (!o.isObject())
        {
            return fail("affected must list objects");
        }

        const Json& p = o["package"];

        if (!p.isNull() && (!p.isObject() || !p["ecosystem"].isString() || !p["name"].isString()))
        {
            return fail("a package needs an ecosystem and a name");
        }

        a->ecosystem = p["ecosystem"].asString();
        a->name = p["name"].asString();

        if (!list(o["versions"], "versions") || !list(o["ranges"], "ranges"))
        {
            return false;
        }

        for (const Json& v : o["versions"].array())
        {
            if (!v.isString())
            {
                return fail("versions must be text");
            }

            a->versions.push_back(v.asString());
        }

        for (const Json& r : o["ranges"].array())
        {
            if (!range(r, a))
            {
                return false;
            }
        }

        return true;
    }

    bool list(const Json& v, const char* what) const
    {
        return v.isNull() || v.isArray() || fail(std::string(what) + " must be a list");
    }

    bool fail(const std::string& m) const
    {
        if (m_why)
        {
            *m_why = m;
        }

        return false;
    }

private:
    bool range(const Json& o, Record::Affected* a) const
    {
        Record::Range r;
        r.type = o["type"].asString();

        if (r.type != "SEMVER" && r.type != "ECOSYSTEM" && r.type != "GIT")
        {
            return fail("unknown range type");
        }

        if (!o["events"].isArray())
        {
            return fail("a range needs events");
        }

        for (const Json& e : o["events"].array())
        {
            if (!event(e, &r))
            {
                return false;
            }
        }

        const auto starts = [](const Record::Event& e)
        {
            return e.kind == Record::EventKind::Introduced;
        };

        if (std::none_of(r.events.begin(), r.events.end(), starts))
        {
            return fail("a range needs an introduced event");
        }

        a->ranges.push_back(std::move(r));
        return true;
    }

    bool event(const Json& e, Record::Range* r) const
    {
        static const struct
        {
            const char* name;
            Record::EventKind kind;
        } kKinds[] =
        {
            { "introduced", Record::EventKind::Introduced },
            { "fixed", Record::EventKind::Fixed },
            { "last_affected", Record::EventKind::LastAffected },
            { "limit", Record::EventKind::Limit }
        };

        if (!e.isObject() || e.size() != 1)
        {
            return fail("an event has exactly one member");
        }

        for (const auto& k : kKinds)
        {
            if (!e.contains(k.name))
            {
                continue;
            }

            if (!e[k.name].isString() || e[k.name].asString().empty())
            {
                return fail("an event's version must be text");
            }

            r->events.push_back({ k.kind, e[k.name].asString() });
            return true;
        }

        return fail("unknown event");
    }

    std::string* m_why;
};

} // namespace

bool Record::validId(std::string_view s)
{
    const auto ok = [](char c)
    {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') ||
               std::string_view(":_.-").find(c) != std::string_view::npos;
    };

    return !s.empty() && s.size() <= 100 && std::all_of(s.begin(), s.end(), ok);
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

    Record r;
    r.id = o["id"].asString();
    r.modified = o["modified"].asString();

    if (!base::Time::parseIso(r.modified))
    {
        return refuse(r.id + ": modified must be a time");
    }

    r.withdrawn = !o["withdrawn"].isNull();

    if (!read.list(o["affected"], "affected"))
    {
        return std::nullopt;
    }

    for (const Json& a : o["affected"].array())
    {
        r.affected.emplace_back();

        if (!read.affected(a, &r.affected.back()))
        {
            if (why)
            {
                *why = r.id + ": " + *why;
            }

            return std::nullopt;
        }
    }

    return r;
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
        auto r = fromJson(o, &reason);

        if (!r)
        {
            if (why)
            {
                *why = reason;
            }

            return std::nullopt;
        }

        out.push_back(std::move(*r));
    }

    return out;
}

} // namespace updraft::osv
