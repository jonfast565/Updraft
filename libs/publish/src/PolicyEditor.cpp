#include "updraft/publish/PolicyEditor.h"

#include "Doc.h"
#include "updraft/base/Text.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/InstallSchedule.h"
#include "updraft/model/Policy.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/StepBack.h"

#include <algorithm>
#include <regex>

namespace updraft::publish
{

using base::Json;
using Obj = Json::Object;

PolicyEditor PolicyEditor::empty()
{
    PolicyEditor editor;

    editor.m_root.set("serial", 0);
    editor.m_root.set("products", Obj());
    editor.m_root.set("valid_days", kDefaultValidDays);
    return editor;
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

    PolicyEditor editor;
    editor.m_root = std::move(*doc);

    if (!editor.m_root.contains("products"))
    {
        editor.m_root.set("products", Obj());
    }

    return editor;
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

    if (const std::string badVersion = Doc::badVersion(version); !badVersion.empty())
    {
        return badVersion;
    }

    if (pct < 0 || pct > 100)
    {
        return "rollout must be 0..100";
    }

    Obj object = product(prod);
    const std::string canon = Doc::canon(version);

    if (Doc::has(Json(object)["recalled"], canon))
    {
        return version + " is recalled: un-recall it first";
    }

    Obj otherObject = Doc::channel(object, channel);
    const std::string old = Json(otherObject)["version"].asString();
    const bool moved = !old.empty() && Doc::canon(old) != canon;

    if (moved)
    {
        otherObject.erase("install_at"); // a schedule belonged to the version it was set for, not to the next one
    }

    if (Json(otherObject)["next"].asString() == canon)
    {
        otherObject.erase("next");
    }

    if (moved)
    {
        otherObject["previous"] = old; // the thing to fall back to
    }
    else if (old.empty())
    {
        otherObject.erase("previous");
    }

    if (Json(otherObject)["previous"].asString() == canon)
    {
        otherObject.erase("previous");
    }

    otherObject["version"] = canon;
    otherObject["rollout_pct"] = pct;

    if (pct < 100 && !otherObject.contains("previous"))
    {
        m_warnings.push_back(
            "rollout " + std::to_string(pct) +
            "% with no previous version: machines outside the rollout will stay on whatever they have");
    }

    Doc::setChannel(object, channel, std::move(otherObject));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::setInstallAt(Obj* entry, const std::string& installAt)
{
    if (installAt.empty())
    {
        entry->erase("install_at");
        return {};
    }

    const auto time = InstallSchedule::parseTime(installAt);

    if (!time)
    {
        return "install-at must be a date and time like 2026-12-20T02:00 or 2026-12-20T02:00:00Z";
    }

    if (*time < base::Time::now())
    {
        m_warnings.push_back("install-at is in the past: machines will install as soon as they have downloaded it");
    }

    (*entry)["install_at"] = installAt;

    static const std::regex offset("(Z|[+-][0-9]{2}:?[0-9]{2})$");
    if (!std::regex_search(installAt, offset))
    {
        m_warnings.push_back(
            "install-at has no UTC offset: every machine uses its own local time (add Z or +01:00 for one moment everywhere)");
    }

    return {};
}

std::string PolicyEditor::setNext(Obj* entry, const Obj& product, const std::string& next)
{
    if (next.empty())
    {
        entry->erase("next");
        return {};
    }

    if (const std::string badVersion = Doc::badVersion(next); !badVersion.empty())
    {
        return badVersion;
    }

    if (Doc::has(Json(product)["recalled"], Doc::canon(next)))
    {
        return next + " is recalled";
    }

    (*entry)["next"] = Doc::canon(next);
    return {};
}

std::string PolicyEditor::setChannelOptions(const std::string& prod, const std::string& channel,
                                            const ChannelOptions& options)
{
    m_warnings.clear();

    Obj object = product(prod);

    if (!Doc::hasChannel(object, channel))
    {
        return prod + " has no channel '" + channel + "'";
    }

    Obj entry = Doc::channel(object, channel);

    if (const std::string why = options.installAt ? setInstallAt(&entry, *options.installAt) : std::string();
        !why.empty())
    {
        return why;
    }

    if (options.predownload && *options.predownload)
    {
        entry["predownload"] = true;
    }

    if (options.predownload && !*options.predownload)
    {
        entry.erase("predownload");
    }

    if (const std::string why = options.next ? setNext(&entry, object, *options.next) : std::string(); !why.empty())
    {
        return why;
    }

    if (options.forceAfterHours && *options.forceAfterHours > 24 * 365)
    {
        return "force-after must be at most 8760 hours";
    }

    if (options.forceAfterHours && *options.forceAfterHours < 0)
    {
        entry.erase("force_after_hours");
    }
    else if (options.forceAfterHours)
    {
        entry["force_after_hours"] = *options.forceAfterHours;
    }

    Doc::setChannel(object, channel, std::move(entry));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::setSchedule(const std::string& prod, const std::string& group, const Json& schedule)
{
    m_warnings.clear();

    if (group.empty())
    {
        return "a schedule needs a host group";
    }

    Obj object = product(prod);

    if (object.empty())
    {
        return "unknown product '" + prod + "'";
    }

    std::string why;
    if (!InstallSchedule::fromJson(schedule, &why))
    {
        return why;
    }

    Obj all = Json(object)["schedules"].object();
    all["host-group:" + group] = schedule;

    object["schedules"] = Json(std::move(all));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::clearSchedule(const std::string& prod, const std::string& group)
{
    m_warnings.clear();

    Obj object = product(prod);
    Obj all = Json(object)["schedules"].object();

    if (!all.erase("host-group:" + group))
    {
        return "no schedule for host group '" + group + "'";
    }

    Doc::put(object, "schedules", std::move(all));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::setRollout(const std::string& prod, const std::string& channel, int pct)
{
    m_warnings.clear();

    if (pct < 0 || pct > 100)
    {
        return "rollout must be 0..100";
    }

    Obj object = product(prod);

    if (!Doc::hasChannel(object, channel))
    {
        return prod + " has no channel '" + channel + "'";
    }

    Obj otherObject = Doc::channel(object, channel);
    otherObject["rollout_pct"] = pct;

    Doc::setChannel(object, channel, std::move(otherObject));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::recall(const std::string& prod, const std::string& version, const std::string& fallbackTo)
{
    m_warnings.clear();

    if (const std::string badVersion = Doc::badVersion(version); !badVersion.empty())
    {
        return badVersion;
    }

    if (!fallbackTo.empty())
    {
        if (const std::string badVersion = Doc::badVersion(fallbackTo); !badVersion.empty())
        {
            return badVersion;
        }
    }

    Obj otherObject = product(prod);

    if (otherObject.empty())
    {
        return "unknown product '" + prod + "'";
    }

    const std::string canon = Doc::canon(version);
    Json recalled = Json(otherObject)["recalled"].isArray() ? Json(otherObject)["recalled"] : Json(Json::Array());

    if (Doc::has(recalled, canon))
    {
        return canon + " is already recalled";
    }

    recalled.push(canon);

    Obj channels = Json(otherObject)["channels"].object();

    const Json before(channels); // a local: iterating a temporary's members would dangle
    for (const auto& [name, value] : before.object())
    {
        Obj object = value.object();

        if (Json(object)["version"].asString() != canon)
        {
            continue;
        }

        const std::string to = fallbackTo.empty() ? Json(object)["previous"].asString() : Doc::canon(fallbackTo);

        if (to.empty())
        {
            return "channel '" + name + "' targets " + canon + " and has no previous version: pass a fallback version";
        }

        if (to == canon || Doc::has(recalled, to))
        {
            return "fallback " + to + " for channel '" + name + "' is itself recalled";
        }

        object["version"] = to;
        object["rollout_pct"] = 100;
        object.erase("previous");
        channels[name] = Json(std::move(object));
        m_warnings.push_back("channel '" + name + "' now targets " + to);
    }

    const Json pins = Json(otherObject)["pins"];
    for (const auto& [key, value] : pins.object())
    {
        if (value.asString() == canon)
        {
            m_warnings.push_back("pin " + key + " still targets the recalled version (it will be ignored by agents)");
        }
    }

    otherObject["channels"] = Json(std::move(channels));
    otherObject["recalled"] = std::move(recalled);
    setProduct(prod, std::move(otherObject));
    return {};
}

std::string PolicyEditor::unrecall(const std::string& prod, const std::string& version)
{
    m_warnings.clear();

    if (const std::string badVersion = Doc::badVersion(version); !badVersion.empty())
    {
        return badVersion;
    }

    Obj object = product(prod);
    Json out = Json::Array();
    bool found = false;

    const Json recalled = Json(object)["recalled"];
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

    object["recalled"] = std::move(out);
    setProduct(prod, std::move(object));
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

    if (const std::string badVersion = Doc::badVersion(version); !badVersion.empty())
    {
        return badVersion;
    }

    Obj object = product(prod);

    if (object.empty())
    {
        return "unknown product '" + prod + "'";
    }

    if (Doc::has(Json(object)["recalled"], Doc::canon(version)))
    {
        return version + " is recalled: pinning to it would be ignored";
    }

    Obj pins = Json(object)["pins"].object();
    pins[key] = Doc::canon(version);

    object["pins"] = Json(std::move(pins));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::unpin(const std::string& prod, const std::string& key)
{
    m_warnings.clear();

    Obj object = product(prod);
    Obj pins = Json(object)["pins"].object();

    if (!pins.erase(key))
    {
        return "no pin '" + key + "'";
    }

    Doc::put(object, "pins", std::move(pins));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::setPlatformOverride(const std::string& prod, const std::string& platform,
                                              const std::string& channel, const std::string& version)
{
    m_warnings.clear();

    if (const std::string badVersion = Doc::badVersion(version); !badVersion.empty())
    {
        return badVersion;
    }

    Obj object = product(prod);

    if (object.empty())
    {
        return "unknown product '" + prod + "'";
    }

    Obj all = Json(object)["platform_overrides"].object();
    Obj per = Json(all)[platform].object();
    per[channel] = Doc::canon(version);
    all[platform] = Json(std::move(per));

    object["platform_overrides"] = Json(std::move(all));
    setProduct(prod, std::move(object));
    return {};
}

std::string PolicyEditor::clearPlatformOverride(const std::string& prod, const std::string& platform,
                                                const std::string& channel)
{
    m_warnings.clear();

    Obj object = product(prod);
    Obj all = Json(object)["platform_overrides"].object();
    Obj per = Json(all)[platform].object();

    if (!per.erase(channel))
    {
        return "no override for " + platform + "/" + channel;
    }

    Doc::put(all, platform, std::move(per));
    Doc::put(object, "platform_overrides", std::move(all));
    setProduct(prod, std::move(object));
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
        if (const auto back = StepBack::parse(o["document"].asString(), nullptr); back && now < back->until)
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
    const Json parsed = Json::parse(json).value_or(Json());
    const auto until = base::Time::parseIso(parsed["expires"].asString());
    const auto days = parsed["valid_days"].integer();

    if (!until)
    {
        return false;
    }

    return *until <= now + (days && *days > 0 && *days <= kMaxValidDays
                                ? std::min(kMonth, std::chrono::hours(*days * 24 / 3))
                                : kMonth);
}

bool PolicyEditor::hasNewKeys(const Json& channel)
{
    return channel.contains("install_at") || channel.contains("predownload") || channel.contains("next");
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

        const auto isNew = [](const auto& entry)
        {
            return hasNewKeys(entry.second);
        };

        if (std::ranges::any_of(product["channels"].object(), isNew))
        {
            return true;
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
