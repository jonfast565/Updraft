#include "updraft/fleet/SealedScript.h"

#include "updraft/base/Crypto.h"

namespace updraft::fleet {

using base::Crypto;
using base::Json;

namespace {

bool reject(std::string *why, const std::string &message)
{
    if (why) *why = message;
    return false;
}

bool bytes(const Json &v, std::size_t size, std::string *out)
{
    auto raw = v.isString() ? Crypto::fromBase64(v.asString(), size) : std::nullopt;
    if (raw) *out = std::move(*raw);
    return raw.has_value();
}

} // namespace

bool SealedScript::read(const Json &o, SealedScript *out, std::string *why)
{
    if (!o.isObject()) return reject(why, "script must be an object");
    for (const auto &[key, v] : o.object())   // a clear part beside the sealed one would be read by somebody and not by others
        if (key != "sealed" && key != "keys" && key != "own" && key != "seal_to") return reject(why, "sealed script: unknown field " + key);
    SealedScript s;
    auto data = o["sealed"].isString() ? Crypto::fromBase64Up(o["sealed"].asString(), kMaxData) : std::nullopt;
    if (!data || data->empty()) return reject(why, "script.sealed must be base64, at most 100 KiB");
    s.data = std::move(*data);
    if (!bytes(o["own"], kSlotBytes, &s.own) || !bytes(o["seal_to"], kKeyBytes, &s.sealTo)) return reject(why, "script.own and script.seal_to must be base64 keys");
    const Json &keys = o["keys"];
    if (!keys.isArray() || keys.size() < 1 || keys.size() > kMaxMachines) return reject(why, "script.keys must hold 1 to 256 keys");
    for (const Json &k : keys.array()) {
        std::string slot;
        if (!bytes(k, kSlotBytes, &slot)) return reject(why, "invalid entry in script.keys");
        s.keys.push_back(std::move(slot));
    }
    *out = std::move(s);
    return true;
}

Json SealedScript::toJson(const SealedScript &s)
{
    Json keys = Json::Array{};
    for (const std::string &k : s.keys) keys.push(Crypto::toBase64(k));
    return Json().set("sealed", Crypto::toBase64(s.data)).set("keys", std::move(keys)).set("own", Crypto::toBase64(s.own)).set("seal_to", Crypto::toBase64(s.sealTo));
}

} // namespace updraft::fleet
