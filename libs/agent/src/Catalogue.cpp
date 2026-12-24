#include "updraft/agent/Catalogue.h"

#include "updraft/base/Crypto.h"

namespace updraft::agent {

namespace {
constexpr const char *kFile = "catalog.file", *kAccepted = "catalog.accepted", *kEtag = "catalog.etag", *kNumbers = "catalog.grants";
constexpr std::chrono::minutes kJudgeAgain{30};       // a certificate may have ended meanwhile
}

Catalogue::Catalogue(StateDb &db, const TrustKeeper &trust, TrustKeeper::Log log) : m_db(db), m_trust(trust), m_log(std::move(log)) {}

bool Catalogue::load(std::string *err)
{
    // an unreadable record is as bad as a damaged one: starting empty would let an old catalogue or a withdrawn grant back in
    if (!m_serials.restore(m_db.readSetting(kAccepted).value_or("unreadable"))) { *err = "the record of accepted catalogues is damaged"; return false; }
    if (!m_numbers.restore(m_db.readSetting(kNumbers).value_or("unreadable"))) { *err = "the record of software grants is damaged"; return false; }
    const std::string text = m_db.setting(kFile);
    std::string why;
    if (!text.empty()) m_catalog = Catalog::parse(text, &why);
    if (!why.empty()) m_log("error", "the stored catalogue cannot be read: " + why);
    return true;
}

std::string Catalogue::etag() const { return current() ? m_db.setting(kEtag) : std::string(); }

std::string Catalogue::take(const std::string &json, const std::string &sigFile, const std::string &etag, base::TimePoint now)
{
    std::string signer, why;
    const std::string bad = m_trust.trust().verify(DocumentKind::Catalog, Right::kSoftware, json, sigFile, m_trust.machineHash(), now, &signer);
    if (!bad.empty()) return "catalogue rejected: " + bad;
    auto next = Catalog::parse(json, &why);
    if (!next) return "the catalogue is invalid: " + why;
    using Verdict = AcceptedSerials::Verdict;
    const std::string hash = base::Crypto::sha256Hex(json), name = "catalogue " + std::to_string(next->serial);
    const Verdict v = m_serials.judge(next->serial, hash, m_trust.trust(), m_trust.machineHash());
    if (v == Verdict::Older) return name + " is older than the one this machine has: ignored";
    if (v == Verdict::Conflict) return name + " changed its content without a new serial: ignored";
    const bool changed = m_db.setting(kFile) != json;
    m_serials.accept(signer, next->serial, hash);
    // the serial first: stopped in between, the same one is stored at the next check
    if (!m_db.setSetting(kAccepted, m_serials.toJson()) || (changed && !m_db.setSetting(kFile, json))) return "cannot store the catalogue: " + m_db.lastError();
    m_db.setSetting(kEtag, etag);
    m_catalog = std::move(next);
    m_judgedSerial = -1;
    if (changed) m_log("info", name + " accepted, signed by " + signer + ": " + std::to_string(m_catalog->packages.size()) + " packages");
    return {};
}

const Catalog *Catalogue::current() const
{
    return m_catalog && m_serials.lastCounts(m_trust.trust(), m_trust.machineHash()) ? &*m_catalog : nullptr;
}

const Catalog::Package *Catalogue::find(std::string_view package) const
{
    const Catalog *c = current();
    return c ? c->find(package) : nullptr;
}

std::int64_t Catalogue::serial() const { return current() ? m_catalog->serial : -1; }

std::set<std::string> Catalogue::icons() const
{
    std::set<std::string> all;
    if (const Catalog *c = current())
        for (const Catalog::Package &p : c->packages)
            if (!p.icon.empty()) all.insert(p.icon);
    return all;
}

void Catalogue::judge(base::TimePoint now) const
{
    const std::int64_t trust = m_trust.trust().serial();
    const bool fresh = now >= m_judgedAt && now - m_judgedAt < kJudgeAgain;
    if (fresh && trust == m_judgedTrust && m_judgedSerial == m_catalog->serial) return;
    m_judged.clear();
    bool anyNews = false;
    for (const Catalog::Package &p : m_catalog->packages) {
        Judged j;
        j.grant = Catalog::grantOf(p, m_trust.trust(), m_trust.machineHash(), now, &j.why);
        bool news = false;
        if (j.grant && !m_numbers.take(*j.grant, &news)) j = {std::nullopt, "its grant is older than one this machine has seen"};
        if (j.grant && j.grant->kind == Grant::Kind::Withdrawn) j = {std::nullopt, "it was withdrawn"};
        anyNews = anyNews || news;
        m_judged[p.id] = std::move(j);
    }
    if (anyNews && !m_db.setSetting(kNumbers, m_numbers.toJson())) {   // what can't be remembered must not count either
        for (auto &[id, j] : m_judged) j = {std::nullopt, "the grants could not be saved"};
        m_log("error", "software grants could not be saved, so none is used: " + m_db.lastError());
        return;
    }
    m_judgedTrust = trust;
    m_judgedSerial = m_catalog->serial;
    m_judgedAt = now;
}

std::optional<Grant> Catalogue::grant(const std::string &package, base::TimePoint now, std::string *why) const
{
    const auto no = [why](std::string text) { if (why) *why = std::move(text); return std::nullopt; };
    const Catalog *c = current();
    if (!c) return no("this machine has no catalogue");
    if (c->expired(now)) return no("the catalogue expired at " + base::Time::toIso(*c->expires));
    judge(now);
    const auto it = m_judged.find(package);
    if (it == m_judged.end()) return no("it is not in the catalogue");
    if (!it->second.grant) return no(it->second.why);
    return it->second.grant;
}

std::map<std::string, std::string> Catalogue::systemNames(std::string_view manager, base::TimePoint now) const
{
    std::map<std::string, std::string> out;
    const Catalog *c = current();
    if (!c || c->expired(now)) return out;
    judge(now);
    for (const auto &[id, j] : m_judged)
        if (const std::string name = j.grant ? j.grant->systemName(manager) : std::string(); !name.empty()) out.emplace(name, id);
    return out;
}

} // namespace updraft::agent
