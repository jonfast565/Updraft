#include "Reader.h"

#include "updraft/osv/Record.h"

#include <algorithm>

namespace updraft::osv
{

bool Reader::affected(const base::Json& o, Record::Affected* a) const
{
    if (!o.isObject())
    {
        return fail("affected must list objects");
    }

    const base::Json& package = o["package"];

    if (!package.isNull() && (!package.isObject() || !package["ecosystem"].isString() || !package["name"].isString()))
    {
        return fail("a package needs an ecosystem and a name");
    }

    a->ecosystem = package["ecosystem"].asString();
    a->name = package["name"].asString();

    if (!list(o["versions"], "versions") || !list(o["ranges"], "ranges"))
    {
        return false;
    }

    for (const base::Json& v : o["versions"].array())
    {
        if (!v.isString())
        {
            return fail("versions must be text");
        }

        a->versions.push_back(v.asString());
    }

    for (const base::Json& r : o["ranges"].array())
    {
        if (!range(r, a))
        {
            return false;
        }
    }

    return true;
}

bool Reader::range(const base::Json& o, Record::Affected* a) const
{
    Record::Range range;
    range.type = o["type"].asString();

    if (range.type != "SEMVER" && range.type != "ECOSYSTEM" && range.type != "GIT")
    {
        return fail("unknown range type");
    }

    if (!o["events"].isArray())
    {
        return fail("a range needs events");
    }

    for (const base::Json& e : o["events"].array())
    {
        if (!event(e, &range))
        {
            return false;
        }
    }

    const auto starts = [](const Record::Event& e)
    {
        return e.kind == Record::EventKind::Introduced;
    };

    if (std::ranges::none_of(range.events, starts))
    {
        return fail("a range needs an introduced event");
    }

    a->ranges.push_back(std::move(range));
    return true;
}

bool Reader::event(const base::Json& e, Record::Range* r) const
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

} // namespace updraft::osv
