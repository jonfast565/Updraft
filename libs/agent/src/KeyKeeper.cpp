#include "updraft/agent/KeyKeeper.h"

#include "updraft/agent/ReportFacts.h"
#include "updraft/agent/StoredValues.h"
#include "updraft/base/Crypto.h"

#include <algorithm>

namespace updraft::agent {

using base::Crypto;
using base::Json;

namespace {
constexpr const char *kKeys = "trust.keys", *kSeen = "trust.seen", *kAbsent = "trust.absent", *kSince = "trust.self_since", *kEtag = "trust.etag", *kFor = "trust.for";

std::vector<std::string> listed(const AgentConfig &c)
{
    std::vector<std::string> out;
    for (const fleet::CommandKey &k : c.commandKeys.keys()) out.push_back(k.publicKey);
    return out;
}
}

KeyKeeper::KeyKeeper(StateDb &db, const AgentConfig &config, Log log)
    : m_db(db), m_config(config), m_log(std::move(log)), m_keys(config.publicKey, listed(config), {}) {}

void KeyKeeper::load()
{
    // A record that can't be read is as bad as a damaged one: the configured key may have been retired.
    m_keys = TrustedKeys(m_config.publicKey, listed(m_config), m_db.readSetting(kKeys).value_or("unreadable"));
    std::string configured = m_config.publicKey;
    for (const std::string &k : listed(m_config)) configured += '|' + Crypto::toBase64(k);
    if (const std::string hash = Crypto::sha256Hex(configured); hash != m_db.setting(kFor)) {   // other keys: a file may matter now
        m_db.setSetting(kAbsent, {});
        m_db.setSetting(kFor, hash);
    }
    for (const char *key : {kSeen, kEtag}) m_db.setSetting(key, {});   // looked at once more: what was refused is still to be reported, or is understood by now
    if (m_keys.problem().empty()) return;
    m_problem = "damaged";
    m_log("error", m_keys.problem() + ": nothing new is accepted until this machine is installed again");
}

std::string KeyKeeper::machineHash() const { return ReportFacts::machineHash(m_keys.idKey(), m_config.machineId); }

fleet::CommandKeys KeyKeeper::commandKeys() const
{
    return m_config.commandKeys.followed([this](const std::string &key) -> std::optional<fleet::CommandKeys::Line> {
        if (!m_keys.problem().empty()) return fleet::CommandKeys::Line{key, {key}, {}};
        const KeyChain *c = m_keys.chainOf(key);
        return c ? std::optional(fleet::CommandKeys::Line{c->root(), c->known(), c->valid()}) : std::nullopt;
    });
}

std::string KeyKeeper::etag() const { return m_db.setting(kEtag); }
void KeyKeeper::setEtag(const std::string &etag) { m_db.setSetting(kEtag, etag); }

Json KeyKeeper::trustFor(const fleet::SignedBy &by) const
{
    if (by.listed) return Json().set("operators", commandKeys().onePerHolder(by.signers).toJson());
    const auto keys = m_keys.publisher();
    const auto it = std::find_if(keys.begin(), keys.end(), [&](const std::string &k) { return !by.signers.empty() && fleet::KeyFingerprint::of(k) == by.signers.front().fingerprint; });
    return Json().set("public_key", it == keys.end() ? std::string() : Crypto::toBase64(*it));
}

bool KeyKeeper::take(const std::string &json)
{
    const std::string hash = Crypto::sha256Hex(json);
    if (hash == seen()) return true;
    TrustedKeys next = m_keys;
    std::string why;
    const auto result = next.adopt(json, &why);
    if (result == TrustedKeys::Adopted::Changed) {
        if (!m_db.setSetting(kKeys, next.toJson())) { m_log("error", "the new keys could not be saved, so they are not used: " + m_db.lastError()); return false; }
        m_keys = std::move(next);
        m_log("info", "signing keys changed: " + std::to_string(m_keys.publisher().size()) + " of the publisher's are valid now");
    }
    if (!why.empty()) m_log("error", "keys.json, all or part of it, is ignored: " + why);
    if (m_keys.problem().empty()) m_problem = why.empty() ? "" : "refused";
    m_db.setSetting(kSeen, hash);
    return true;
}

std::string KeyKeeper::seen() const { return m_db.setting(kSeen); }

bool KeyKeeper::due(base::TimePoint now, bool urgent) const
{
    const auto last = StoredValues::time(m_db.setting(kAbsent));
    return urgent || !last || *last > now || now - *last >= std::chrono::hours(24);
}

void KeyKeeper::absent(base::TimePoint now) { m_db.setSetting(kAbsent, StoredValues::timeText(now)); }

void KeyKeeper::ranAs(const std::string &selfVersion)
{
    const auto now = base::Version::parse(selfVersion), before = base::Version::parse(m_db.setting(kSince));
    if (now && (!before || *now < *before)) m_db.setSetting(kSince, now->toString());
}

std::string KeyKeeper::downgradeRefusal(const base::Version &version) const
{
    if (!m_keys.movedOn()) return {};
    const auto since = base::Version::parse(m_db.setting(kSince));
    if (since && version >= *since) return {};
    return version.toString() + " may not know the publisher's new signing key, and this machine depends on it";
}

Json KeyKeeper::fingerprints(const std::vector<std::string> &keys)
{
    Json out = Json::Array{};
    for (const std::string &k : keys) out.push(fleet::KeyFingerprint::of(k));
    return out;
}

Json KeyKeeper::report() const
{
    std::vector<std::string> commands;
    for (const fleet::CommandKey &k : commandKeys().keys()) commands.push_back(k.publicKey);
    Json r = Json().set("sequence", m_keys.sequence()).set("publisher", fingerprints(m_keys.publisher())).set("commands", fingerprints(m_config.commandKeys.empty() ? m_keys.publisher() : commands));
    return m_problem.empty() ? r : r.set("problem", m_problem);
}

} // namespace updraft::agent
