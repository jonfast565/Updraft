#include "ProductReader.h"

#include "updraft/base/Json.h"
#include "updraft/legacy/Attempt.h"
#include "updraft/legacy/Later.h"
#include "updraft/legacy/ProductState.h"

namespace updraft::legacy
{

std::optional<ProductState> ProductReader::read(const base::Json& o)
{
    ProductState state;

    if (!o.isObject() || !version(o["installed"], &state.installed) || !time(o["installed_at"], &state.installedAt) ||
        !time(o["restart_asked"], &state.restartAsked) || !choices(o, &state))
    {
        return std::nullopt;
    }

    state.installer = o["installer"].asString();
    state.removing = o["removing"].asBool(false);

    if (!o.contains("last"))
    {
        return state;
    }

    const auto last = attempt(o["last"]);

    if (!last)
    {
        return std::nullopt;
    }

    state.last = *last;
    return state;
}

std::optional<Attempt> ProductReader::attempt(const base::Json& l)
{
    const auto result = Attempt::fromName(l["result"].asString());
    std::optional<base::Version> currentVersion;
    std::optional<base::TimePoint> at;

    if (!result || !version(l["version"], &currentVersion) || !currentVersion || !time(l["at"], &at) || !at ||
        !l["message"].isString())
    {
        return std::nullopt;
    }

    return Attempt
    {
        *result,
        *currentVersion,
        *at,
        l["message"].asString()
    };
}

base::Json ProductReader::write(const ProductState& p)
{
    base::Json object = base::Json::Object{};

    if (p.installed)
    {
        object.set("installed", p.installed->toString());
    }

    if (p.installedAt)
    {
        object.set("installed_at", base::Time::toIso(*p.installedAt));
    }

    if (p.restartAsked)
    {
        object.set("restart_asked", base::Time::toIso(*p.restartAsked));
    }

    writeChoices(p, &object);

    if (!p.installer.empty())
    {
        object.set("installer", p.installer);
    }

    if (p.removing)
    {
        object.set("removing", true);
    }

    if (p.last.result == Attempt::Result::None)
    {
        return object;
    }

    object.set("last", write(p.last));
    return object;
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

    std::optional<base::Version> currentVersion;
    Later later;

    if (!version(o["later"]["version"], &currentVersion) || !currentVersion || !time(o["later"]["at"], &later.at))
    {
        return false;
    }

    later.version = *currentVersion;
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
