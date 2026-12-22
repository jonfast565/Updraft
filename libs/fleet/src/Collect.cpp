#include "updraft/fleet/Collect.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Vms.h"

#include <algorithm>

namespace updraft::fleet {

using base::Json;

namespace {
bool reject(std::string *why, const char *text)
{
    if (why) *why = text;
    return false;
}
} // namespace

// It becomes a folder name in the archive: no dots at the front, and nothing a path is made of.
bool Collect::validName(std::string_view s)
{
    const auto plain = [](char c) { return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || c == '_' || c == '-'; };
    return !s.empty() && s.size() <= 40 && std::all_of(s.begin(), s.end(), plain);
}

namespace {
// Each once, all of them valid; a missing list is an empty one.
bool readNames(const Json &list, bool (*valid)(std::string_view), std::vector<std::string> *out)
{
    if (!list.isNull() && !list.isArray()) return false;
    for (const Json &n : list.array()) {
        if (!n.isString() || !valid(n.asString()) || out->size() >= Collect::kMaxNames) return false;
        if (std::find(out->begin(), out->end(), n.asString()) != out->end()) return false;
        out->push_back(n.asString());
    }
    return true;
}
} // namespace

std::string Collect::describe() const
{
    std::string out = base::Text::join(names, ", ");
    for (const std::string &vm : vms) out += (out.empty() ? "" : ", ") + std::string("the screen of ") + vm;
    return out;
}

bool Collect::read(const Json &o, Collect *out, std::string *why)
{
    if (!o.isObject()) return reject(why, "collect must be an object");
    for (const auto &[key, v] : o.object())
        if (key != "names" && key != "vms" && key != "seal_to") return reject(why, "collect: unknown field");
    Collect c;
    if (!readNames(o["names"], &validName, &c.names)) return reject(why, "collect.names: at most 16, each once, of lower-case letters, digits, - and _");
    if (!readNames(o["vms"], &Vms::validName, &c.vms)) return reject(why, "collect.vms: at most 16 names of VMs, each once");
    if (c.names.empty() && c.vms.empty()) return reject(why, "collect needs names or vms");
    if (c.names.size() + c.vms.size() > kMaxNames) return reject(why, "collect: at most 16 names and vms together");
    if (!c.vms.empty() && std::find(c.names.begin(), c.names.end(), kPictures) != c.names.end()) return reject(why, "collect.names: vm-screens holds the pictures");
    const auto key = o["seal_to"].isString() ? base::Crypto::fromBase64(o["seal_to"].asString(), kKeyBytes) : std::nullopt;
    if (!key) return reject(why, "collect.seal_to must be a public key");
    c.sealTo = *key;
    *out = std::move(c);
    return true;
}

Json Collect::toJson(const Collect &c)
{
    Json names = Json::Array{};
    for (const std::string &n : c.names) names.push(n);
    Json vms = Json::Array{};
    for (const std::string &n : c.vms) vms.push(n);
    Json o;
    if (!c.names.empty()) o.set("names", std::move(names));
    if (!c.vms.empty()) o.set("vms", std::move(vms));   // an agent that does not know it refuses the whole command
    return o.set("seal_to", base::Crypto::toBase64(c.sealTo));
}

} // namespace updraft::fleet
