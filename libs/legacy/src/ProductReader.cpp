#include "ProductReader.h"

#include "updraft/base/Json.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Later.h"
#include "updraft/legacy/ProductState.h"

namespace updraft::legacy
{

std::optional<ProductState> ProductReader::read(const base::Json& o)
{
    ProductState p;

    if (!o.isObject() || !version(o["installed"], &p.installed) || !time(o["installed_at"], &p.installedAt) ||
        !time(o["restart_asked"], &p.restartAsked) || !choices(o, &p))
    {
        return std::nullopt;
    }

    p.installer = o["installer"].asString();
    p.removing = o["removing"].asBool(false);

    if (!o.contains("last"))
    {
        return p;
    }

    const auto last = attempt(o["last"]);

    if (!last)
    {
        return std::nullopt;
    }

    p.last = *last;
    return p;
}

std::optional<Attempt> ProductReader::attempt(const base::Json& l)
{
    const auto result = Attempt::fromName(l["result"].asString());
    std::optional<base::Version> v;
    std::optional<base::TimePoint> at;

    if (!result || !version(l["version"], &v) || !v || !time(l["at"], &at) || !at || !l["message"].isString())
    {
        return std::nullopt;
    }

    return Attempt
    {
        *result,
        *v,
        *at,
        l["message"].asString()
    };
}

base::Json ProductReader::write(const ProductState& p)
{
    base::Json o = base::Json::Object{};

    if (p.installed)
    {
        o.set("installed", p.installed->toString());
    }

    if (p.installedAt)
    {
        o.set("installed_at", base::Time::toIso(*p.installedAt));
    }

    if (p.restartAsked)
    {
        o.set("restart_asked", base::Time::toIso(*p.restartAsked));
    }

    writeChoices(p, &o);

    if (!p.installer.empty())
    {
        o.set("installer", p.installer);
    }

    if (p.removing)
    {
        o.set("removing", true);
    }

    if (p.last.result == Attempt::Result::None)
    {
        return o;
    }

    o.set("last", write(p.last));
    return o;
}

bool ProductReader::choices(const base::Json& o, ProductState* p)
{
    if (!version(o["previous"], &p->previous) || !version(o["skipped"], &p->skipped) ||
        !version(o["offered"], &p->offered) || !time(o["since"], &p->since))
    {
        return false;
    }

    p->channel = o["channel"].asString();

    if (p->channel.size() > 80 || (!o["channel"].isNull() && p->channel.empty()))
    {
        return false;
    }

    if (!o.contains("later"))
    {
        return true;
    }

    std::optional<base::Version> v;
    Later later;

    if (!version(o["later"]["version"], &v) || !v || !time(o["later"]["at"], &later.at))
    {
        return false;
    }

    later.version = *v;
    p->later = later;
    return true;
}

void ProductReader::writeChoices(const ProductState& p, base::Json* o)
{
    if (p.previous)
    {
        o->set("previous", p.previous->toString());
    }

    if (p.skipped)
    {
        o->set("skipped", p.skipped->toString());
    }

    if (p.offered)
    {
        o->set("offered", p.offered->toString());
    }

    if (p.since)
    {
        o->set("since", base::Time::toIso(*p.since));
    }

    if (!p.channel.empty())
    {
        o->set("channel", p.channel);
    }

    if (!p.later)
    {
        return;
    }

    base::Json later = base::Json().set("version", p.later->version.toString());

    if (p.later->at)
    {
        later.set("at", base::Time::toIso(*p.later->at));
    }

    o->set("later", std::move(later));
}

bool ProductReader::version(const base::Json& v, std::optional<base::Version>* out)
{
    if (v.isNull())
    {
        return true;
    }

    *out = base::Version::parse(v.asString());
    return out->has_value();
}

bool ProductReader::time(const base::Json& v, std::optional<base::TimePoint>* out)
{
    if (v.isNull())
    {
        return true;
    }

    *out = base::Time::parseIso(v.asString());
    return out->has_value();
}

} // namespace updraft::legacy
