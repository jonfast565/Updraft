#include "updraft/publish/PolicyEditor.h"

#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/StepBack.h"

#include <regex>

namespace updraft::publish
{

using base::Json;
using Obj = Json::Object;

namespace
{

// Small reads and edits on the policy document.
class Doc
{
public:
    static std::string badVersion(const std::string& v)
    {
        return base::Version::parse(v) ? std::string() : "'" + v + "' is not a valid semantic version";
    }

    static std::string canon(const std::string& v) { return base::Version::parse(v)->toString(); }

    static bool has(const Json& array, const std::string& v)
    {
        for (const Json& e : array.array())
        {
            if (e.isString() && e.asString() == v)
            {
                return true;
            }
        }

        return false;
    }

    // `o[key]` replaced by `value`, or removed when `value` is an empty object.
    static void put(Obj& o, std::string_view key, Obj value)
    {
        if (value.empty())
        {
            o.erase(key);
        }
        else
        {
            o[key] = Json(std::move(value));
        }
    }

    static Obj channel(const Obj& product, const std::string& name) { return Json(product)["channels"][name].object(); }

    static void setChannel(Obj& product, const std::string& name, Obj c)
    {
        Obj channels = Json(product)["channels"].object();
        channels[name] = Json(std::move(c));
        product["channels"] = Json(std::move(channels));
    }

    static bool hasChannel(const Obj& product, const std::string& name)
    {
        return Json(product)["channels"].contains(name);
    }
};

} // namespace

PolicyEditor PolicyEditor::empty()
{
    PolicyEditor e;
    e.m_root.set("serial", 0);
    e.m_root.set("products", Obj());
    e.m_root.set("valid_days", kDefaultValidDays);
    return e;
}

base::Result<PolicyEditor> PolicyEditor::parse(std::string_view json)
{
    if (base::Text::trimmed(json).empty())
    {
        return empty();
    }

    std::string why;
    auto doc = Json::parse(json, &why);

    if (!doc || !doc->isObject())
    {
        return base::Error
        {
            base::Error::Kind::Parse,
            "policy is not valid JSON: " + (why.empty() ? "not an object" : why)
        };
    }

    if (!Policy::fromJson(json, &why))
    {
        return base::Error
        {
            base::Error::Kind::Parse,
            "existing policy is invalid: " + why
        };
    }

    PolicyEditor e;
    e.m_root = std::move(*doc);

    if (!e.m_root.contains("products"))
    {
        e.m_root.set("products", Obj());
    }

    return e;
}

void PolicyEditor::setProduct(const std::string& name, Obj p)
{
    Obj all = m_root["products"].object();
    all[name] = Json(std::move(p));
    m_root.set("products", std::move(all));
}

std::string PolicyEditor::promote(const std::string& prod, const std::string& channel, const std::string& version,
                                  int pct)
{
    m_warnings.clear();

    if (prod.empty() || channel.empty())
    {
        return "product and channel are required";
    }

    if (const std::string e = Doc::badVersion(version); !e.empty())
    {
        return e;
    }

    if (pct < 0 || pct > 100)
    {
        return "rollout must be 0..100";
    }

    Obj p = product(prod);
    const std::string v = Doc::canon(version);

    if (Doc::has(Json(p)["recalled"], v))
    {
        return version + " is recalled: un-recall it first";
    }

    Obj c = Doc::channel(p, channel);
    const std::string old = Json(c)["version"].asString();
    const bool moved = !old.empty() && Doc::canon(old) != v;

    if (moved)
    {
        c.erase("install_at"); // a schedule belonged to the version it was set for, not to the next one
    }

    if (Json(c)["next"].asString() == v)
    {
        c.erase("next");
    }

    if (moved)
    {
        c["previous"] = old; // the thing to fall back to
    }
    else if (old.empty())
    {
        c.erase("previous");
    }

    if (Json(c)["previous"].asString() == v)
    {
        c.erase("previous");
    }

    c["version"] = v;
    c["rollout_pct"] = pct;

    if (pct < 100 && !c.contains("previous"))
    {
        m_warnings.push_back(
            "rollout " + std::to_string(pct) +
            "% with no previous version: machines outside the rollout will stay on whatever they have");
    }

    Doc::setChannel(p, channel, std::move(c));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::setChannelOptions(const std::string& prod, const std::string& channel,
                                            const ChannelOptions& o)
{
    m_warnings.clear();
    Obj p = product(prod);

    if (!Doc::hasChannel(p, channel))
    {
        return prod + " has no channel '" + channel + "'";
    }

    Obj c = Doc::channel(p, channel);

    if (o.installAt && o.installAt->empty())
    {
        c.erase("install_at");
    }

    if (o.installAt && !o.installAt->empty())
    {
        const auto t = InstallSchedule::parseTime(*o.installAt);

        if (!t)
        {
            return "install-at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z";
        }

        if (*t < base::Time::now())
        {
            m_warnings.push_back("install-at is in the past: machines will install as soon as they have downloaded it");
        }

        c["install_at"] = *o.installAt;

        static const std::regex offset("(Z|[+-][0-9]{2}:?[0-9]{2})$");
        if (!std::regex_search(*o.installAt, offset))
        {
            m_warnings.push_back(
                "install-at has no UTC offset: every machine uses its own local time (add Z or +01:00 for one moment everywhere)");
        }
    }

    if (o.predownload && *o.predownload)
    {
        c["predownload"] = true;
    }

    if (o.predownload && !*o.predownload)
    {
        c.erase("predownload");
    }

    if (o.next && o.next->empty())
    {
        c.erase("next");
    }

    if (o.next && !o.next->empty())
    {
        if (const std::string e = Doc::badVersion(*o.next); !e.empty())
        {
            return e;
        }

        if (Doc::has(Json(p)["recalled"], Doc::canon(*o.next)))
        {
            return *o.next + " is recalled";
        }

        c["next"] = Doc::canon(*o.next);
    }

    if (o.forceAfterHours && *o.forceAfterHours > 24 * 365)
    {
        return "force-after must be at most 8760 hours";
    }

    if (o.forceAfterHours && *o.forceAfterHours < 0)
    {
        c.erase("force_after_hours");
    }
    else if (o.forceAfterHours)
    {
        c["force_after_hours"] = *o.forceAfterHours;
    }

    Doc::setChannel(p, channel, std::move(c));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::setSchedule(const std::string& prod, const std::string& group, const Json& schedule)
{
    m_warnings.clear();

    if (group.empty())
    {
        return "a schedule needs a host group";
    }

    Obj p = product(prod);

    if (p.empty())
    {
        return "unknown product '" + prod + "'";
    }

    std::string why;
    if (!InstallSchedule::fromJson(schedule, &why))
    {
        return why;
    }

    Obj all = Json(p)["schedules"].object();
    all["host-group:" + group] = schedule;
    p["schedules"] = Json(std::move(all));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::clearSchedule(const std::string& prod, const std::string& group)
{
    m_warnings.clear();
    Obj p = product(prod);
    Obj all = Json(p)["schedules"].object();

    if (!all.erase("host-group:" + group))
    {
        return "no schedule for host group '" + group + "'";
    }

    Doc::put(p, "schedules", std::move(all));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::setRollout(const std::string& prod, const std::string& channel, int pct)
{
    m_warnings.clear();

    if (pct < 0 || pct > 100)
    {
        return "rollout must be 0..100";
    }

    Obj p = product(prod);

    if (!Doc::hasChannel(p, channel))
    {
        return prod + " has no channel '" + channel + "'";
    }

    Obj c = Doc::channel(p, channel);
    c["rollout_pct"] = pct;
    Doc::setChannel(p, channel, std::move(c));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::recall(const std::string& prod, const std::string& version, const std::string& fallbackTo)
{
    m_warnings.clear();

    if (const std::string e = Doc::badVersion(version); !e.empty())
    {
        return e;
    }

    if (!fallbackTo.empty())
    {
        if (const std::string e = Doc::badVersion(fallbackTo); !e.empty())
        {
            return e;
        }
    }

    Obj p = product(prod);

    if (p.empty())
    {
        return "unknown product '" + prod + "'";
    }

    const std::string v = Doc::canon(version);
    Json recalled = Json(p)["recalled"].isArray() ? Json(p)["recalled"] : Json(Json::Array());

    if (Doc::has(recalled, v))
    {
        return v + " is already recalled";
    }

    recalled.push(v);
    Obj channels = Json(p)["channels"].object();

    const Json before(channels); // a local: iterating a temporary's members would dangle
    for (const auto& [name, value] : before.object())
    {
        Obj c = value.object();

        if (Json(c)["version"].asString() != v)
        {
            continue;
        }

        const std::string to = fallbackTo.empty() ? Json(c)["previous"].asString() : Doc::canon(fallbackTo);

        if (to.empty())
        {
            return "channel '" + name + "' targets " + v + " and has no previous version: pass a fallback version";
        }

        if (to == v || Doc::has(recalled, to))
        {
            return "fallback " + to + " for channel '" + name + "' is itself recalled";
        }

        c["version"] = to;
        c["rollout_pct"] = 100;
        c.erase("previous");
        channels[name] = Json(std::move(c));
        m_warnings.push_back("channel '" + name + "' now targets " + to);
    }

    const Json pins = Json(p)["pins"];
    for (const auto& [key, value] : pins.object())
    {
        if (value.asString() == v)
        {
            m_warnings.push_back("pin " + key + " still targets the recalled version (it will be ignored by agents)");
        }
    }

    p["channels"] = Json(std::move(channels));
    p["recalled"] = std::move(recalled);
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::unrecall(const std::string& prod, const std::string& version)
{
    m_warnings.clear();

    if (const std::string e = Doc::badVersion(version); !e.empty())
    {
        return e;
    }

    Obj p = product(prod);
    Json out = Json::Array();
    bool found = false;

    const Json recalled = Json(p)["recalled"];
    for (const Json& v : recalled.array())
    {
        if (v.asString() == Doc::canon(version))
        {
            found = true;
        }
        else
        {
            out.push(v);
        }
    }

    if (!found)
    {
        return version + " is not recalled";
    }

    p["recalled"] = std::move(out);
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::pin(const std::string& prod, const std::string& key, const std::string& version)
{
    m_warnings.clear();

    if (key.rfind("machine:", 0) != 0 && key.rfind("host-group:", 0) != 0)
    {
        return "pin key must be machine:<id> or host-group:<name>";
    }

    if (key.find(':') == key.size() - 1)
    {
        return "pin key is missing its id";
    }

    if (const std::string e = Doc::badVersion(version); !e.empty())
    {
        return e;
    }

    Obj p = product(prod);

    if (p.empty())
    {
        return "unknown product '" + prod + "'";
    }

    if (Doc::has(Json(p)["recalled"], Doc::canon(version)))
    {
        return version + " is recalled: pinning to it would be ignored";
    }

    Obj pins = Json(p)["pins"].object();
    pins[key] = Doc::canon(version);
    p["pins"] = Json(std::move(pins));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::unpin(const std::string& prod, const std::string& key)
{
    m_warnings.clear();
    Obj p = product(prod);
    Obj pins = Json(p)["pins"].object();

    if (!pins.erase(key))
    {
        return "no pin '" + key + "'";
    }

    Doc::put(p, "pins", std::move(pins));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::setPlatformOverride(const std::string& prod, const std::string& platform,
                                              const std::string& channel, const std::string& version)
{
    m_warnings.clear();

    if (const std::string e = Doc::badVersion(version); !e.empty())
    {
        return e;
    }

    Obj p = product(prod);

    if (p.empty())
    {
        return "unknown product '" + prod + "'";
    }

    Obj all = Json(p)["platform_overrides"].object();
    Obj per = Json(all)[platform].object();
    per[channel] = Doc::canon(version);
    all[platform] = Json(std::move(per));
    p["platform_overrides"] = Json(std::move(all));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::clearPlatformOverride(const std::string& prod, const std::string& platform,
                                                const std::string& channel)
{
    m_warnings.clear();
    Obj p = product(prod);
    Obj all = Json(p)["platform_overrides"].object();
    Obj per = Json(all)[platform].object();

    if (!per.erase(channel))
    {
        return "no override for " + platform + "/" + channel;
    }

    Doc::put(all, platform, std::move(per));
    Doc::put(p, "platform_overrides", std::move(all));
    setProduct(prod, std::move(p));
    return {};
}

std::string PolicyEditor::addStepBack(const std::string& document, const std::string& signatures)
{
    m_warnings.clear();
    std::string why;
    const auto made = StepBack::parse(document, &why);

    if (!made || !Signatures::parse(signatures, &why))
    {
        return why;
    }

    Json all = Json::Array();

    for (const Json& o : m_root["step_backs"].array())
    {
        const auto other = StepBack::parse(o["document"].asString(), nullptr);
        if (!other || other->product != made->product || other->from != made->from || other->to != made->to)
        {
            all.push(o);
        }
    }

    if (all.size() >= Policy::kMaxStepBacks)
    {
        return "machines may already go back in " + std::to_string(Policy::kMaxStepBacks) +
               " ways: wait until some have ended";
    }

    all.push(Json().set("document", document).set("signatures", signatures));
    m_root.set("step_backs", std::move(all));
    return {};
}

void PolicyEditor::dropEnded(base::TimePoint now)
{
    if (!m_root.contains("step_backs"))
    {
        return;
    }

    Json good = Json::Array();

    for (const Json& o : m_root["step_backs"].array())
    {
        if (const auto s = StepBack::parse(o["document"].asString(), nullptr); s && now < s->until)
        {
            good.push(o);
        }
    }

    Obj top = m_root.object();

    if (good.size() == 0)
    {
        top.erase("step_backs");
    }
    else
    {
        top["step_backs"] = std::move(good);
    }

    m_root = Json(std::move(top));
}

std::string PolicyEditor::setValidity(int days)
{
    if (days < 0 || days > kMaxValidDays)
    {
        return "a policy can be valid for 1 to " + std::to_string(kMaxValidDays) + " days, or never expire";
    }

    Obj top = m_root.object();
    top.erase("expires");
    top.erase("valid_days");

    if (days > 0)
    {
        top["valid_days"] = days;
    }

    m_root = Json(std::move(top));
    return {};
}

bool PolicyEditor::renewalDue(std::string_view json, base::TimePoint now)
{
    constexpr std::chrono::hours kMonth{ 30 * 24 };
    const Json o = Json::parse(json).value_or(Json());
    const auto until = base::Time::parseIso(o["expires"].asString());
    const auto days = o["valid_days"].integer();

    if (!until)
    {
        return false;
    }

    return *until <= now + (days && *days > 0 && *days <= kMaxValidDays
                                ? std::min(kMonth, std::chrono::hours(*days * 24 / 3))
                                : kMonth);
}

// The newer keys are only readable by an agent that knows them: "format": 2 says so, so an older one refuses
// instead of ignoring them.
bool PolicyEditor::usesNewKeys(const Json& root)
{
    for (const auto& [name, product] : root["products"].object())
    {
        if (product.contains("schedules"))
        {
            return true;
        }

        for (const auto& [cname, c] : product["channels"].object())
        {
            if (c.contains("install_at") || c.contains("predownload") || c.contains("next"))
            {
                return true;
            }
        }
    }

    return false;
}

std::optional<PolicyEditor::Signed> PolicyEditor::finish(std::string_view secretKey, std::string* error,
                                                         base::TimePoint now)
{
    dropEnded(now);
    Json root = m_root;
    const std::int64_t next = serial() + 1;
    Obj top = root.object();
    top["serial"] = next;

    if (usesNewKeys(root))
    {
        top["format"] = 2;
    }
    else
    {
        top.erase("format");
    }

    if (const auto days = root["valid_days"].integer(); days && *days > 0 && *days <= kMaxValidDays)
    {
        top["expires"] = base::Time::toIso(now + std::chrono::hours(24 * *days));
    }

    root = Json(std::move(top));
    Signed s;
    s.serial = next;
    s.expires = root["expires"].asString();
    s.json = root.dump(4) + "\n";
    std::string why;
    const auto made = Policy::fromJson(s.json, &why);

    if (made && made->expired(now))
    {
        why = "it expired at " + s.expires;
    }

    if (!why.empty() || !made)
    {
        if (error)
        {
            *error = "the edited policy is invalid (nothing written): " + why;
        }

        return std::nullopt;
    }

    s.signature = Signatures::file(DocumentKind::Policy, s.json, secretKey);

    if (s.signature.empty())
    {
        if (error)
        {
            *error = "it could not be approved: is the key a valid 64-byte Ed25519 secret key?";
        }

        return std::nullopt;
    }

    m_root = std::move(root);
    return s;
}

} // namespace updraft::publish
