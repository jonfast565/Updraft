#include "updraft/fleet/Collect.h"

#include "updraft/base/Crypto.h"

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

bool Collect::read(const Json &o, Collect *out, std::string *why)
{
    if (!o.isObject()) return reject(why, "collect must be an object");
    for (const auto &[key, v] : o.object())
        if (key != "names" && key != "seal_to") return reject(why, "collect: unknown field");
    if (!o["names"].isArray() || o["names"].size() < 1 || o["names"].size() > kMaxNames) return reject(why, "collect.names must be 1 to 16 names");
    Collect c;
    for (const Json &n : o["names"].array()) {
        if (!n.isString() || !validName(n.asString())) return reject(why, "collect.names: lower-case letters, digits, - and _ only");
        if (std::find(c.names.begin(), c.names.end(), n.asString()) != c.names.end()) return reject(why, "collect.names: a name is there twice");
        c.names.push_back(n.asString());
    }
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
    return Json().set("names", std::move(names)).set("seal_to", base::Crypto::toBase64(c.sealTo));
}

} // namespace updraft::fleet
