#include "updraft/rotation/Readiness.h"

#include "updraft/base/Time.h"
#include "updraft/fleet/CommandKeys.h"

#include <algorithm>

namespace updraft::rotation {

using base::Json;
using base::Time;
using fleet::KeyFingerprint;

namespace {
bool has(const Json &list, const std::string &fingerprint)
{
    return list.isArray() && std::any_of(list.array().begin(), list.array().end(), [&](const Json &f) { return f.asString() == fingerprint; });
}
}

std::string Readiness::whyNot(const Json &m, const std::string &now, const std::string &before, std::int64_t serial)
{
    const Json &t = m["trust"];
    if (!t.isObject()) return "Has not said which keys it trusts; its agent may be too old";
    if (const std::string &p = t["problem"].asString(); !p.empty()) return p == "damaged" ? "Its record of keys is damaged: install it again" : "It refused the published keys";
    const auto said = Time::parseIso(t["received"].asString()), seen = Time::parseIso(m["last_seen"].asString());
    if (!said || !seen || *seen - *said > kStale) return "Has not said lately which keys it trusts";
    if (!has(t["publisher"], now)) return has(t["publisher"], before) ? "Does not know the new key yet" : "Trusts another publisher's key";
    if (has(t["commands"], before) && !has(t["commands"], now)) return "Does not take commands from the new key yet";
    if (serial > 0 && t["policy"].asInt() < serial) return "Has not taken a policy signed with the new key yet";
    return {};
}

std::vector<Holdup> Readiness::check(const Json &machines, const std::string &newKey, const std::string &oldKey, std::int64_t serial)
{
    const std::string now = KeyFingerprint::of(newKey), before = KeyFingerprint::of(oldKey);
    if (!machines.isArray() || machines.size() == 0) return {{"nobody", "No machine has reported", "Nothing shows that the new key arrived"}};
    std::vector<Holdup> out;
    for (const Json &m : machines.array()) {
        const std::string why = whyNot(m, now, before, serial);
        if (why.empty()) continue;
        const std::string &label = m["label"].asString(), &host = m["hostname"].asString(), &id = m["id"].asString();
        out.push_back({id, !label.empty() ? label : !host.empty() ? host : id, why, true});
    }
    return out;
}

std::vector<Holdup> Readiness::trusting(const Json &machines, const std::string &newKey, const std::string &oldKey) { return check(machines, newKey, oldKey, 0); }

std::vector<Holdup> Readiness::accepted(const Json &machines, const std::string &newKey, const std::string &oldKey, std::int64_t serial) { return check(machines, newKey, oldKey, serial); }

} // namespace updraft::rotation
