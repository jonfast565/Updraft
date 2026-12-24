#include "updraft/lite/Catalogue.h"

#include "updraft/base/Crypto.h"
#include "updraft/lite/Files.h"
#include "updraft/model/Signatures.h"

#include <chrono>
#include <utility>

namespace updraft::lite {

namespace {
constexpr const char *kFile = "catalog.jsn", *kSignature = "catalog.sig";
constexpr std::chrono::hours kLookAgain{24 * 30};      // a certificate may have ended meanwhile
}

void Catalogue::load()
{
    std::string why;
    if (!Files::exists(m_host, path(kFile))) return;
    const auto bytes = Files::read(m_host, path(kFile), Catalog::kMaxBytes, &why);
    const auto signature = bytes ? Files::read(m_host, path(kSignature), Signatures::kMaxBytes, &why) : std::nullopt;
    auto c = signature ? Catalog::parse(*bytes, &why) : std::nullopt;
    // a file that is not the one accepted last is as good as none: it is fetched again
    if (!c || m_state.catalogues.judge(c->serial, base::Crypto::sha256Hex(*bytes), m_trust, m_machine) != AcceptedSerials::Verdict::Same) return;
    m_file = {*bytes, *signature};
    m_catalog = std::move(c);
    judge();
}

std::string Catalogue::fetch()
{
    const auto file = Release::catalogue(m_host, m_config, m_file);
    if (!file) return file.error().kind == base::Error::Kind::NotFound ? std::string() : file.error().message;
    const std::string why = take(*file);
    judge();                                           // the trust file may be a new one, too
    return why;
}

std::string Catalogue::take(const Release::Signed &file)
{
    std::string signer, why = m_trust.verify(DocumentKind::Catalog, Right::kSoftware, file.bytes, file.signature, m_machine, m_host.now(), &signer);
    if (!why.empty()) return "The software catalogue: " + why;
    if (m_catalog && file.bytes == m_file.bytes) return {};
    auto next = Catalog::parse(file.bytes, &why);
    if (!next) return "The software catalogue is invalid: " + why;
    using Verdict = AcceptedSerials::Verdict;
    const std::string hash = base::Crypto::sha256Hex(file.bytes), name = "Catalogue " + std::to_string(next->serial);
    const Verdict v = m_state.catalogues.judge(next->serial, hash, m_trust, m_machine);
    if (v == Verdict::Older) return name + " is older than one that was already used here";
    if (v == Verdict::Conflict) return name + " changed without a new number";
    const AcceptedSerials before = m_state.catalogues;
    m_state.catalogues.accept(signer, next->serial, hash);
    if (!m_save(&why)) { m_state.catalogues = before; return why; }   // not remembered, not used
    m_file = file;
    m_catalog = std::move(next);
    return keep(file);
}

// A computer that stops in between has a file that is not the one it accepted, and fetches it again.
std::string Catalogue::keep(const Release::Signed &file) const
{
    std::string why;
    for (const auto &[name, bytes] : {std::pair{kFile, &file.bytes}, std::pair{kSignature, &file.signature}}) {
        m_host.remove(path(name));
        if (!Files::write(m_host, path(name), *bytes, &why)) return why;
    }
    return {};
}

const Catalog *Catalogue::current() const { return m_catalog && m_state.catalogues.lastCounts(m_trust, m_machine) ? &*m_catalog : nullptr; }

const Catalog::Package *Catalogue::find(std::string_view id) const
{
    const Catalog *c = current();
    return c ? c->find(id) : nullptr;
}

Catalogue::Judged Catalogue::judged(const Catalog::Package &p, const std::set<std::string> &good, State *next)
{
    Judged j;
    const std::string hash = base::Crypto::sha256Hex(p.grant + "\n" + p.grantSignatures).substr(0, 32);
    j.grant = good.count(hash) ? Grant::parse(p.grant, &j.why) : Catalog::grantOf(p, m_trust, m_machine, m_host.now(), &j.why);
    if (!j.grant) return j;
    next->checked.good.insert(hash);
    if (!next->grants.take(*j.grant, nullptr)) return {std::nullopt, "its grant is older than one this computer has seen"};
    if (j.grant->kind == Grant::Kind::Withdrawn) return {std::nullopt, "it was withdrawn"};
    return j;
}

void Catalogue::judge()
{
    m_judged.clear();
    if (!m_catalog) return;
    const base::TimePoint now = m_host.now();
    State next = m_state;
    State::Checked &c = next.checked;
    if (c.trust != m_trust.serial() || !c.since || now < *c.since || now - *c.since > kLookAgain) c = {m_trust.serial(), now, {}};
    const std::set<std::string> good = std::exchange(c.good, {});   // only what is still in the catalogue is kept
    if (good.empty() && !m_catalog->packages.empty()) m_host.working("Checking the software catalogue");
    for (const Catalog::Package &p : m_catalog->packages) m_judged[p.id] = judged(p, good, &next);
    if (next.toJson() == m_state.toJson()) return;
    std::swap(m_state, next);
    std::string why;
    if (m_save(&why)) return;
    std::swap(m_state, next);                          // what can't be remembered must not count either
    for (auto &[id, j] : m_judged) j = {std::nullopt, "it could not be remembered: " + why};
}

std::optional<Grant> Catalogue::grant(const std::string &id, std::string *why) const
{
    const auto no = [why](std::string text) { if (why) *why = std::move(text); return std::nullopt; };
    const Catalog *c = current();
    if (!c) return no("this computer has no software catalogue");
    if (c->expired(m_host.now())) return no("the software catalogue has expired");
    const auto it = m_judged.find(id);
    if (it == m_judged.end()) return no("it is not in the software catalogue");
    return it->second.grant ? it->second.grant : no(it->second.why);
}

} // namespace updraft::lite
