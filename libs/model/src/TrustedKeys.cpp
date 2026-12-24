#include "updraft/model/TrustedKeys.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/SignedDocument.h"

#include <algorithm>

namespace updraft {

using base::Crypto;
using base::Json;

TrustedKeys::TrustedKeys(std::string publisher, std::vector<std::string> others, std::string_view saved)
    : m_publisher(Crypto::fromBase64(publisher, Crypto::kPublicKeyBytes).value_or(std::string())), m_publisherText(std::move(publisher)), m_idKey(m_publisherText), m_others(std::move(others))
{
    if (saved.empty() || read(saved)) return;
    m_problem = "the record of trusted keys is damaged";
    m_chains = {};
}

bool TrustedKeys::read(std::string_view saved)
{
    const auto o = Json::parse(saved);
    if (!o || (*o)["format"].integer() != 1 || !(*o)["id_key"].isString() || !(*o)["keys"].isObject()) return false;
    const auto file = KeyFile::parse((*o)["keys"].dump(), nullptr);
    const std::string idKey = (*o)["id_key"].asString();
    const auto id = Crypto::fromBase64(idKey, Crypto::kPublicKeyBytes);
    if (!file || !id) return false;
    // A configured key that is not in what was learned is a new publisher's: the owner starts afresh with it.
    for (const KeyChain &c : file->chains()) if (concerns(c)) m_chains.put(c);
    const KeyChain *mine = m_chains.find(m_publisher);
    if (*id == m_publisher || (mine && mine->knows(*id))) m_idKey = idKey;
    return true;
}

bool TrustedKeys::concerns(const KeyChain &c) const
{
    return c.knows(m_publisher) || std::any_of(m_others.begin(), m_others.end(), [&](const std::string &k) { return c.knows(k); });
}

std::string TrustedKeys::toJson() const
{
    if (!m_problem.empty() || m_chains.chains().empty()) return {};
    return Json().set("format", 1).set("id_key", m_idKey).set("keys", *Json::parse(m_chains.dump())).dump();
}

TrustedKeys::Adopted TrustedKeys::adopt(std::string_view keysJson, std::string *why)
{
    why->clear();
    const auto refuse = [why](std::string text) { *why = std::move(text); return Adopted::Refused; };
    if (!m_problem.empty()) return refuse(m_problem);
    std::string bad;
    const auto file = KeyFile::parse(keysJson, &bad);
    if (!file) return refuse("keys.json is not valid: " + bad);
    KeyFile next = m_chains;
    bool changed = false;
    for (const KeyChain &c : file->chains()) {
        if (!concerns(c)) continue;
        const KeyChain *have = nullptr;
        for (const std::string &k : c.known()) if (!have) have = m_chains.find(k);
        if (have && have->continues(c)) continue;                                   // the same, or an older one
        if (have && !c.continues(*have)) { *why = "keys.json contradicts the keys this machine knows"; continue; }
        if (!have && c.sequence() == 0) continue;
        if (const std::string no = next.put(c); !no.empty()) { *why = "keys.json is not valid: " + no; continue; }
        changed = true;
    }
    if (!changed) return why->empty() ? Adopted::Same : Adopted::Refused;
    m_chains = std::move(next);
    return Adopted::Changed;
}

std::vector<std::string> TrustedKeys::keysFor(std::string_view configured) const
{
    if (!m_problem.empty() || configured.empty()) return {};
    const KeyChain *c = m_chains.find(configured);
    return c ? c->valid() : std::vector<std::string>{std::string(configured)};
}

std::int64_t TrustedKeys::sequence() const
{
    std::int64_t out = 0;
    for (const KeyChain &c : m_chains.chains()) out = std::max(out, c.sequence());
    return out;
}

bool TrustedKeys::movedOn() const
{
    const KeyChain *c = m_chains.find(m_publisher);
    return c && !c->isValid(m_publisher);
}

std::string TrustedKeys::verify(std::string_view document, std::string_view signature) const
{
    if (!m_problem.empty()) return m_problem;
    if (m_publisher.empty()) return "invalid public key";
    std::string bad;
    for (const std::string &k : publisher())
        if (bad = SignedDocument::verify(document, signature, Crypto::toBase64(k)); bad.empty()) return {};
    return bad;
}

std::string TrustedKeys::verifyManifest(std::string_view document, std::string_view signature) const
{
    const std::string bad = verify(document, signature);
    const KeyChain *c = bad.empty() || !m_problem.empty() ? nullptr : m_chains.find(m_publisher);
    if (!c) return bad;
    const std::string hash = Crypto::sha256Hex(document);
    for (const std::string &k : c->known())
        if (c->keeps(k, hash) && SignedDocument::verify(document, signature, Crypto::toBase64(k)).empty()) return {};
    return bad;
}

} // namespace updraft
