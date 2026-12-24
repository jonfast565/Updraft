#include "updraft/model/KeyChain.h"

#include "updraft/base/Crypto.h"

#include <algorithm>
#include <set>

namespace updraft {

using base::Crypto;
using base::Json;

namespace {

bool has(const std::vector<std::string> &list, std::string_view key) { return std::find(list.begin(), list.end(), key) != list.end(); }

// Exactly these members: something this version does not know could change what a step means.
bool only(const Json &o, std::initializer_list<std::string_view> names)
{
    return o.isObject() && std::all_of(o.object().begin(), o.object().end(), [&](const auto &m) { return std::find(names.begin(), names.end(), m.first) != names.end(); });
}

std::optional<std::string> keyFrom(const Json &v) { return v.isString() ? Crypto::fromBase64(v.asString(), Crypto::kPublicKeyBytes) : std::nullopt; }

bool isHash(const Json &v)
{
    const std::string s = v.asString();
    return v.isString() && s.size() == 64 && std::all_of(s.begin(), s.end(), [](char c) { return (c >= '0' && c <= '9') || (c >= 'a' && c <= 'f'); });
}

}

// ---- a chain -----------------------------------------------------------------------------------------------------------

std::string KeyChain::hashOfRoot(const std::string &root) { return Crypto::sha256Hex("updraft-key-root|" + root); }

bool KeyChain::knows(std::string_view key) const { return has(m_known, key); }
bool KeyChain::isValid(std::string_view key) const { return has(m_valid, key); }

bool KeyChain::keeps(std::string_view retiredKey, std::string_view manifestSha256) const
{
    return std::any_of(m_retired.begin(), m_retired.end(), [&](const Retired &r) { return r.key == retiredKey && has(r.manifests, manifestSha256); });
}

bool KeyChain::continues(const KeyChain &older) const
{
    return m_root == older.m_root && m_steps.size() >= older.m_steps.size()
           && std::equal(older.m_steps.begin(), older.m_steps.end(), m_steps.begin(), [](const Step &a, const Step &b) { return a.payload == b.payload; });
}

bool KeyChain::signedBy(const Step &s, std::string_view key)
{
    return std::any_of(s.signatures.begin(), s.signatures.end(), [&](const Signature &g) { return g.key == key && Crypto::verify(s.payload, g.signature, key); });
}

std::string KeyChain::payload(Action a, std::string_view key, const std::vector<std::string> &manifests) const
{
    Json o = Json().set("type", kType).set("format", 1).set("root", Crypto::toBase64(m_root)).set("sequence", sequence() + 1).set("previous", m_last)
                 .set("action", a == Action::Add ? "add" : "retire").set("key", Crypto::toBase64(key));
    if (a == Action::Add) return o.dump();
    Json list = Json::Array{};
    for (const std::string &m : manifests) list.push(m);
    return o.set("manifests", std::move(list)).dump();
}

std::string KeyChain::append(Step s)
{
    if (m_steps.size() >= kMaxSteps) return "the chain is too long";
    if (s.signatures.empty() || s.signatures.size() > 2) return "a step has one or two signatures";
    // Nothing in the payload is believed before a key of this chain vouches for it.
    if (std::none_of(m_valid.begin(), m_valid.end(), [&](const std::string &k) { return signedBy(s, k); })) return "a step is not signed by a key that is valid there";
    std::string bad;
    const auto o = Json::parse(s.payload, &bad);
    if (!o || !only(*o, {"type", "format", "root", "sequence", "previous", "action", "key", "manifests"})) return "a step is not valid";
    if ((*o)["type"].asString() != kType || (*o)["format"].integer() != 1) return "a step is of a kind this version does not know";
    if (keyFrom((*o)["root"]) != m_root || (*o)["sequence"].integer() != sequence() + 1 || (*o)["previous"].asString() != m_last) return "a step does not follow the one before";
    const auto key = keyFrom((*o)["key"]);
    const std::string action = (*o)["action"].asString();
    if (!key || (action != "add" && action != "retire") || (*o).contains("manifests") != (action == "retire")) return "a step is not valid";
    if (std::string why = action == "add" ? add(*key, s) : retire(*key, (*o)["manifests"], s); !why.empty()) return why;
    m_last = Crypto::sha256Hex(s.payload);
    m_steps.push_back(std::move(s));
    return {};
}

std::string KeyChain::add(const std::string &key, const Step &s)
{
    if (m_valid.size() >= kMaxValid) return "two keys are valid already";
    if (knows(key)) return "a key can't come back";
    if (s.signatures.size() != 2 || !signedBy(s, key)) return "the new key did not sign its own step";
    m_known.push_back(key);
    m_valid.push_back(key);
    return {};
}

std::string KeyChain::retire(const std::string &key, const Json &manifests, const Step &s)
{
    if (m_valid.size() != 2 || !isValid(key)) return "only one of two valid keys can be retired";
    const std::string &other = m_valid[0] == key ? m_valid[1] : m_valid[0];
    if (s.signatures.size() != 1 || !signedBy(s, other)) return "a key can only be retired by the other one";
    if (!manifests.isArray() || manifests.size() > kMaxManifests || !std::all_of(manifests.array().begin(), manifests.array().end(), isHash)) return "the list of manifests is not valid";
    Retired r{key, {}};
    for (const Json &m : manifests.array()) r.manifests.push_back(m.asString());
    m_retired.push_back(std::move(r));
    std::erase(m_valid, key);
    return {};
}

std::optional<KeyChain> KeyChain::read(const Json &o, std::string *why)
{
    const auto fail = [why](std::string text) { if (why) *why = std::move(text); return std::nullopt; };
    const auto root = only(o, {"root", "steps"}) ? keyFrom(o["root"]) : std::nullopt;
    if (!root || !o["steps"].isArray() || o["steps"].size() > kMaxSteps) return fail("a chain is not valid");
    KeyChain c(*root);
    for (const Json &j : o["steps"].array()) {
        Step s;
        const auto payload = only(j, {"payload", "signatures"}) && j["payload"].isString() ? Crypto::fromBase64Up(j["payload"].asString(), KeyFile::kMaxBytes) : std::nullopt;
        if (!payload || !j["signatures"].isArray() || j["signatures"].size() > 2) return fail("a step is not valid");
        s.payload = *payload;
        for (const Json &g : j["signatures"].array()) {
            const auto key = only(g, {"key", "signature"}) ? keyFrom(g["key"]) : std::nullopt;
            const auto sig = Crypto::fromBase64(g["signature"].asString(), Crypto::kSignatureBytes);
            if (!key || !sig) return fail("a signature is not valid");
            s.signatures.push_back({*key, *sig});
        }
        if (std::string bad = c.append(std::move(s)); !bad.empty()) return fail("step " + std::to_string(c.sequence() + 1) + ": " + bad);
    }
    return c;
}

Json KeyChain::toJson() const
{
    Json steps = Json::Array{};
    for (const Step &s : m_steps) {
        Json signatures = Json::Array{};
        for (const Signature &g : s.signatures) signatures.push(Json().set("key", Crypto::toBase64(g.key)).set("signature", Crypto::toBase64(g.signature)));
        steps.push(Json().set("payload", Crypto::toBase64(s.payload)).set("signatures", std::move(signatures)));
    }
    return Json().set("root", Crypto::toBase64(m_root)).set("steps", std::move(steps));
}

// ---- the file ----------------------------------------------------------------------------------------------------------

std::optional<KeyFile> KeyFile::parse(std::string_view text, std::string *why)
{
    const auto fail = [why](std::string t) { if (why) *why = std::move(t); return std::nullopt; };
    if (text.size() > kMaxBytes) return fail("it is too big");
    std::string bad;
    const auto o = Json::parse(text, &bad);
    if (!o) return fail(bad);
    if (!only(*o, {"format", "chains"}) || (*o)["format"].integer() != 1) return fail("it is of a kind this version does not know");
    if (!(*o)["chains"].isArray() || (*o)["chains"].size() > kMaxChains) return fail("chains is not valid");
    KeyFile f;
    for (const Json &j : (*o)["chains"].array()) {
        auto c = KeyChain::read(j, &bad);
        if (!c) return fail(bad);
        if (f.find(c->root())) return fail("two chains share a key");
        if (std::string no = f.put(std::move(*c)); !no.empty()) return fail(no);
    }
    return f;
}

std::string KeyFile::dump() const
{
    Json chains = Json::Array{};
    for (const KeyChain &c : m_chains) chains.push(c.toJson());
    return Json().set("format", 1).set("chains", std::move(chains)).dump(1) + "\n";
}

const KeyChain *KeyFile::find(std::string_view key) const
{
    const auto it = std::find_if(m_chains.begin(), m_chains.end(), [&](const KeyChain &c) { return c.knows(key); });
    return it == m_chains.end() ? nullptr : &*it;
}

std::string KeyFile::put(KeyChain chain)
{
    KeyChain *same = nullptr;
    for (KeyChain &c : m_chains) {
        if (c.root() == chain.root()) { same = &c; continue; }
        if (std::any_of(chain.known().begin(), chain.known().end(), [&](const std::string &k) { return c.knows(k); })) return "two chains share a key";
    }
    if (same) { *same = std::move(chain); return {}; }
    if (m_chains.size() >= kMaxChains) return "too many chains";
    m_chains.push_back(std::move(chain));
    return {};
}

std::string KeyFile::beside(const std::string &policyPath)
{
    const std::size_t slash = policyPath.rfind('/');
    return (slash == std::string::npos ? std::string() : policyPath.substr(0, slash + 1)) + kName;
}

} // namespace updraft
