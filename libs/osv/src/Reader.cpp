#include "Reader.h"

#include "updraft/osv/Record.h"

namespace updraft::osv
{

bool Reader::affected(const base::Json& o, Record::Affected* a) const
{
    if (!o.isObject())
    {
        return fail("affected must list objects");
    }

    const base::Json& p = o["package"];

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

    for (const base::Json& e : o["events"].array())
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

    if (std::ranges::none_of(r.events, starts))
    {
        return fail("a range needs an introduced event");
    }

    a->ranges.push_back(std::move(r));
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
