#include "ServerSigner.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/certs/Renewal.h"
#include "updraft/keys/SigningKey.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"
#include "updraft/secret_store/FileStore.h"

#include <algorithm>
#include <iostream>

using updraft::Account;
using updraft::AccountCertificate;
using updraft::DocumentKind;
using updraft::KeyFingerprint;
using updraft::Right;
using updraft::TrustFile;
using updraft::base::Crypto;
using updraft::base::Fs;
using updraft::base::Time;
using updraft::certs::Renewal;
using updraft::keys::KeyRing;
using updraft::keys::SavedKey;
using updraft::keys::SigningKey;
using updraft::publish::CatalogChanges;
using updraft::publish::CatalogEditor;
using updraft::publish::Destination;
using updraft::publish::PolicyChanges;
using updraft::publish::PolicyEditor;
using updraft::publish::PolicyFile;
using updraft::publish::PolicyPublisher;

namespace {
using Rule = updraft::accounts::RateLimiter::Rule;
const Rule kPerPerson{20, std::chrono::seconds(30)}, kForAll{60, std::chrono::seconds(15)};
constexpr std::size_t kMaxNames = 4096, kMaxRecorded = 400;

std::string newKey() { return Crypto::generateKeyPair().secretKey; }
}

std::string ServerSigner::Options::problem(const Options &o, const std::string &updates, const std::string &rootFile)
{
    if (!o.on()) return {};
    if (o.account.empty() || o.keys.empty()) return "the signer needs both an account and a folder for its keys (--sign-as, --sign-keys)";
    if (updates.empty() || rootFile.empty()) return "the signer needs --updates, where it publishes, and --root, which says what it may do";
    if (!Account::validId(o.account)) return "'" + o.account + "' can't be the name of an account";
    // Links are followed: what counts is where the keys would really lie.
    std::error_code ec;
    const auto real = [&ec](const std::string &p) { return std::filesystem::weakly_canonical(Fs::path(Fs::absolutePath(p)), ec); };
    const auto keys = real(o.keys), folder = real(updates);
    const auto inside = [](const std::filesystem::path &what, const std::filesystem::path &where) { return std::mismatch(where.begin(), where.end(), what.begin(), what.end()).first == where.end(); };
    return inside(keys, folder) || inside(folder, keys) ? "the signer's keys must not lie in the folder that is handed out, nor around it" : std::string();
}

bool ServerSigner::start(const Options &o, const std::string &updates, TimePoint now, std::string *err)
{
    if (*err = Options::problem(o, updates, m_trust.hasRoot() ? "root" : ""); !err->empty()) return false;
    if (!o.on()) return true;
    auto store = updraft::secret_store::FileStore::open(o.keys, err);
    if (!store) return false;
    m_folder = o.keys;
    m_updates = updates;
    m_ring = std::make_unique<KeyRing>(std::move(store), m_folder + "/keys.json");
    const auto active = m_ring->all(err);
    if (!err->empty()) return false;
    Names n = names();
    const auto mine = m_ring->signer();
    // Another name than last time, and nobody knows the key there is: it may have been given up for a reason, so it gets no second chance.
    const bool fresh = !mine || (n.askedAs != o.account && !listed(mine->publicKey));
    if (fresh && (!m_ring->add(newKey(), err))) return false;
    if (fresh) n.account = o.account;
    n.askedAs = o.account;
    if (!keep(n)) { *err = "can't write to " + m_folder; return false; }
    tick(now);
    std::cerr << toCompare(waiting());
    return true;
}

std::string ServerSigner::toCompare(const std::string &request)
{
    const auto r = Renewal::parse(request, nullptr);
    if (!r || r->hasProof()) return {};
    return "note: " + r->account() + " waits for its certificate. Whoever grants it compares this fingerprint: " + r->fingerprint() + "\n";
}

ServerSigner::Names ServerSigner::names() const
{
    const auto text = Fs::readFile(m_folder + "/account.json", kMaxNames);
    const Json o = text ? Json::parse(*text).value_or(Json()) : Json();
    return {o["asked_as"].asString(), o["account"].asString(), o["next"].asString()};
}

bool ServerSigner::keep(const Names &n) const
{
    return Fs::writeFileAtomic(m_folder + "/account.json", Json().set("asked_as", n.askedAs).set("account", n.account).set("next", n.next).dump(1) + "\n", Fs::Access::Private, nullptr);
}

const Account *ServerSigner::listed(const std::string &publicKey) const
{
    const auto &file = m_trust.now().file();
    return file ? file->holder(KeyFingerprint::of(publicKey)) : nullptr;
}

PolicyPublisher ServerSigner::folder() const
{
    Destination to;
    to.kind = Destination::Kind::Folder;
    to.folder = m_updates;
    return PolicyPublisher(to, {});
}

// ---- what it signs -------------------------------------------------------------------------------------------------------

// What it publishes for people: a kind of document, what gives the right to sign it, and how changes to one are made.
struct ServerSigner::Paper {
    struct Made { std::string json, signature; std::int64_t serial = 0; std::string changes; std::vector<std::string> warnings; };
    DocumentKind kind;
    const char *right, *name, *recordedAs;
    updraft::base::Result<PolicyFile> (*current)(const PolicyPublisher &);
    PolicyPublisher::Outcome (*publish)(const PolicyPublisher &, const PolicyFile &, const updraft::Trust &);
    // From the one that is there, "" for none; *status: what to answer when it can't be made.
    std::optional<Made> (*make)(const std::string &there, const Json &changes, const std::string &key, const updraft::Trust &, TimePoint now, std::string *why, int *status);

    static const Paper &policy();
    static const Paper &catalog();
};

const ServerSigner::Paper &ServerSigner::Paper::policy()
{
    static const Paper p{DocumentKind::Policy, Right::kPolicy, "policy", "policy-signed", [](const PolicyPublisher &f) { return f.current(); },
        [](const PolicyPublisher &f, const PolicyFile &file, const updraft::Trust &trust) { return f.publish(file, trust); },
        [](const std::string &there, const Json &list, const std::string &key, const updraft::Trust &, TimePoint now, std::string *why, int *status) -> std::optional<Made> {
            auto editor = PolicyEditor::parse(there);
            if (!editor) { *why = editor.error().message; *status = 409; return std::nullopt; }
            Made m;
            const auto changes = PolicyChanges::parse(list, why);
            if (!changes || !(*why = changes->apply(&*editor, &m.warnings)).empty()) return std::nullopt;
            const auto done = editor->finish(key, why, now);
            if (!done) return std::nullopt;
            m.json = done->json; m.signature = done->signature; m.serial = done->serial; m.changes = changes->describe();
            return m;
        }};
    return p;
}

const ServerSigner::Paper &ServerSigner::Paper::catalog()
{
    static const Paper p{DocumentKind::Catalog, Right::kSoftware, "catalogue", "catalog-signed", [](const PolicyPublisher &f) { return f.catalog(); },
        [](const PolicyPublisher &f, const PolicyFile &file, const updraft::Trust &trust) { return f.publishCatalog(file, trust); },
        [](const std::string &there, const Json &list, const std::string &key, const updraft::Trust &trust, TimePoint now, std::string *why, int *status) -> std::optional<Made> {
            auto editor = CatalogEditor::parse(there);
            if (!editor) { *why = editor.error().message; *status = 409; return std::nullopt; }
            const auto changes = CatalogChanges::parse(list, why);
            if (!changes || !(*why = changes->apply(&*editor, trust, now)).empty()) return std::nullopt;
            const auto done = editor->finish(key, why, now);
            return done ? std::optional(Made{done->json, done->signature, done->serial, changes->describe(), {}}) : std::nullopt;
        }};
    return p;
}

// ---- its own certificate -------------------------------------------------------------------------------------------------

// One key waits at a time. The name is written first: a key without one would be asked for in the wrong name.
bool ServerSigner::prepare(const std::string &id, std::string *why)
{
    if (const auto next = m_ring->next(); next && !m_ring->remove(next->publicKey, why)) return false;
    Names n = names();
    n.next = id;
    if (!keep(n)) { *why = "can't write to " + m_folder; return false; }
    return m_ring->addNext(newKey(), why);
}

void ServerSigner::tick(TimePoint now)
{
    if (!on()) return;
    m_problem.clear();
    if (const auto next = m_ring->next(); next && listed(next->publicKey)) {
        Names n = names();
        if (m_ring->activateNext(&m_problem)) {
            n.account = n.next;
            n.next.clear();
            keep(n);
            m_audit.changed("signer-renewed", listed(next->publicKey)->id, Json().set("key", KeyFingerprint::of(next->publicKey)), now);
        }
    }
    const auto active = m_ring->signer();
    const Account *me = active ? listed(active->publicKey) : nullptr;
    if (!me) return;
    for (const Paper *paper : {&Paper::policy(), &Paper::catalog()}) signAgain(*paper, now);
    const std::string fingerprint = KeyFingerprint::of(active->publicKey);
    const auto c = std::find_if(me->certificates.begin(), me->certificates.end(), [&](const AccountCertificate &x) { return KeyFingerprint::of(x.key) == fingerprint; });
    if (!m_ring->next() && c != me->certificates.end() && now >= c->until - AccountCertificate::kRenewBefore) prepare(me->id, &m_problem);
}

// A policy ends with the certificate that signed it, and so does a catalogue. One this server signed with an earlier key of its own, and that
// still counts, is signed once more with the present one: the same words, the next number. So is one whose own date is near.
void ServerSigner::signAgain(const Paper &paper, TimePoint now)
{
    const updraft::Trust &trust = m_trust.now();
    const auto active = m_ring->signer();
    const auto there = paper.current(folder());
    if (!there || there->json.empty() || !trust.signingProblem(paper.right, active->publicKey, now).empty()) return;
    if (!trust.vouched(paper.kind, paper.right, there->json, there->signature, now).empty()) return;
    const auto signatures = updraft::Signatures::parse(there->signature, nullptr);
    const auto by = [&](const SavedKey &k) {
        return std::any_of(signatures->list.begin(), signatures->list.end(), [&](const updraft::Signature &s) { return s.key == KeyFingerprint::of(k.publicKey); });
    };
    const auto all = m_ring->all();
    const bool ending = PolicyEditor::renewalDue(there->json, now);
    if ((by(*active) && !ending) || std::none_of(all.begin(), all.end(), by)) return;   // current, or a person's
    const auto key = m_ring->signingKey();
    int status = 0;
    const auto done = key.ok() ? paper.make(there->json, Json(Json::Array{Json().set("do", "resign")}), key.key, trust, now, &m_problem, &status) : std::nullopt;
    if (!done) return;
    if (const std::string why = paper.publish(folder(), {done->json, done->signature}, trust).why; !why.empty()) { m_problem = why; return; }
    m_audit.changed(paper.recordedAs, listed(active->publicKey)->id, Json().set("serial", done->serial).set("changes", by(*active) ? "resign (it was about to expire)" : "resign (its own key was renewed)"), now);
}

std::string ServerSigner::waiting() const
{
    if (!on()) return {};
    const Names n = names();
    const auto active = m_ring->signer(), next = m_ring->next();
    if (next) {
        const std::string present = n.next == n.account || (active && listed(active->publicKey) && listed(active->publicKey)->id == n.next) ? m_ring->secretOf(active->publicKey).key : std::string();
        return Renewal::make(n.next, m_ring->secretOf(next->publicKey).key, present);
    }
    if (!active || listed(active->publicKey)) return {};
    const auto &file = m_trust.now().file();
    const bool gone = file && (std::find(file->revoked.begin(), file->revoked.end(), n.account) != file->revoked.end());
    return gone ? std::string() : Renewal::make(n.account, m_ring->secretOf(active->publicKey).key, {});
}

ServerSigner::Json ServerSigner::state(TimePoint now) const
{
    if (!on()) return Json();
    const Names n = names();
    const auto active = m_ring->signer(), next = m_ring->next();
    const Account *me = active ? listed(active->publicKey) : nullptr;
    Json o = Json().set("account", me ? me->id : n.account).set("fingerprint", active ? KeyFingerprint::of(active->publicKey) : std::string());
    std::string problem = m_problem;
    if (problem.empty() && !me) problem = waiting().empty() ? "this server's account was revoked: give it a new key" : "it waits for its certificate";
    if (problem.empty()) problem = m_trust.now().signingProblem(Right::kPolicy, active->publicKey, now);
    if (me) o.set("until", Time::toIso(me->until()));
    if (next) o.set("next", Json().set("account", n.next).set("fingerprint", KeyFingerprint::of(next->publicKey)));
    return o.set("problem", problem);
}

ServerSigner::Answer ServerSigner::replace(const std::string &newId, TimePoint now)
{
    if (!on()) return {409, Json().set("message", "This server has no signer (--sign-as).")};
    const auto &file = m_trust.now().file();
    const bool used = file && (file->find(newId) || std::find(file->revoked.begin(), file->revoked.end(), newId) != file->revoked.end());
    if (!Account::validId(newId) || used) return {400, Json().set("message", used ? "That name was used before. Choose another one." : "That can't be the name of an account.")};
    std::string why;
    if (!prepare(newId, &why)) return {500, Json().set("message", why)};
    m_audit.changed("signer-replaced", newId, Json().set("key", KeyFingerprint::of(m_ring->next()->publicKey)), now);
    std::cerr << toCompare(waiting());
    return {200, Json().set("signer", state(now)).set("ok", true)};
}

// ---- certificates of machines --------------------------------------------------------------------------------------------

std::optional<updraft::certs::Certificate> ServerSigner::own(TimePoint now) const
{
    const auto active = on() ? m_ring->signer() : std::nullopt;
    const Account *me = active ? listed(active->publicKey) : nullptr;
    if (!me) return std::nullopt;
    for (const AccountCertificate &c : me->certificates)
        if (c.key == active->publicKey && c.from <= now && now < c.until) return updraft::certs::Certificate::parse(c.x509, nullptr);
    return std::nullopt;
}

std::optional<updraft::certs::Certificate> ServerSigner::certifyMachine(const std::string &machine, const std::string &key, updraft::certs::Issuer::Validity v, TimePoint now) const
{
    const auto mine = own(now);
    const auto issuer = mine ? updraft::certs::Issuer::with(*mine, m_ring->secretOf(m_ring->signer()->publicKey).key, nullptr) : std::nullopt;
    return issuer ? issuer->issueMachine(machine, key, v, nullptr) : std::nullopt;
}

std::optional<ServerSigner::TimePoint> ServerSigner::machinesUntil(TimePoint now) const
{
    const auto mine = own(now);
    return mine ? std::optional(mine->until()) : std::nullopt;
}

bool ServerSigner::issued(const updraft::certs::Certificate &c, TimePoint now) const
{
    const auto mine = own(now);
    return mine && c.issuedBy(*mine);
}

// ---- signing for people --------------------------------------------------------------------------------------------------

ServerSigner::Answer ServerSigner::refuse(int status, const std::string &why, TimePoint now)
{
    m_audit.signingRefused(why, now);
    return {status, Json().set("message", why).set("ok", false)};
}

std::string ServerSigner::settingsProblem(updraft::SettingsSchema::Part part, const std::string &machine, TimePoint now) const
{
    const auto active = on() ? m_ring->signer() : std::nullopt;
    const Account *me = active ? listed(active->publicKey) : nullptr;
    if (!me) return "this server's key has no certificate";
    if (!me->covers(machine)) return "this server may not decide for that machine";
    return m_trust.now().signingProblem(updraft::SettingsFile::rightFor(part), active->publicKey, now);
}

std::optional<std::string> ServerSigner::signSettings(const updraft::SettingsFile &f, TimePoint now) const
{
    if (!settingsProblem(f.part, f.machine, now).empty()) return std::nullopt;
    const auto key = m_ring->signingKey();
    return key.ok() ? std::optional(updraft::Signatures::file(DocumentKind::Settings, f.dump(), key.key)) : std::nullopt;
}

std::string ServerSigner::presentKey(TimePoint now) const
{
    const auto c = own(now);
    return c ? c->key() : std::string();
}

std::string ServerSigner::agree(const std::string &mine, const std::string &theirs) const
{
    if (!on()) return {};
    for (const std::string &secret : m_ring->openingKeys())
        if (secret.substr(32) == mine) return updraft::base::Crypto::agree(secret, theirs);
    return {};
}

ServerSigner::Answer ServerSigner::changePolicy(const Json &body, const std::string &who, TimePoint now) { return change(Paper::policy(), body, who, now); }
ServerSigner::Answer ServerSigner::changeCatalog(const Json &body, const std::string &who, TimePoint now) { return change(Paper::catalog(), body, who, now); }

ServerSigner::Answer ServerSigner::change(const Paper &paper, const Json &body, const std::string &who, TimePoint now)
{
    if (!on()) return {409, Json().set("message", "This server signs nothing. Sign with your own key.").set("ok", false)};
    if (!m_limits.take("person " + who, kPerPerson) || !m_limits.take("all", kForAll)) return refuse(429, "Too many changes in a short time. Wait a minute.", now);
    const std::string name = paper.name;
    if (!body["changes"].isArray() || !body["base"].isString()) return refuse(400, "expected {\"base\", \"changes\"}", now);
    const updraft::Trust &trust = m_trust.now();
    const auto active = m_ring->signer();
    const auto key = m_ring->signingKey();
    if (!key.ok()) return refuse(500, key.error, now);
    std::string why = trust.signingProblem(paper.right, active->publicKey, now);
    if (!why.empty()) return refuse(409, "This server may not sign that: " + why + ".", now);
    const auto there = paper.current(folder());
    if (!there) return refuse(500, there.error().message, now);
    if (body["base"].asString() != (there->json.empty() ? std::string() : Crypto::sha256Hex(there->json))) return refuse(409, "Someone changed the " + name + ". Review it again.", now);
    // What somebody changed without a signature that counts is never signed over, unless a person looked through it and says so.
    const bool resign = body["changes"].size() == 1 && body["changes"][0]["do"].asString() == "resign";
    if (!there->json.empty() && !resign)
        if (why = trust.vouched(paper.kind, paper.right, there->json, there->signature, now); !why.empty())
            return refuse(409, "No machine accepts the current " + name + " (" + why + "). Review it and sign it again first.", now);
    if (there->json.empty() && resign) return refuse(409, "There is no " + name + " to sign.", now);
    int status = 400;
    const auto made = paper.make(there->json, body["changes"], key.key, trust, now, &why, &status);
    if (!made) return refuse(status, why, now);
    if (why = paper.publish(folder(), {made->json, made->signature}, trust).why; !why.empty()) return refuse(500, why, now);
    m_audit.changed(paper.recordedAs, listed(active->publicKey)->id, Json().set("serial", made->serial).set("changes", updraft::fleet::AuditEntry::clean(made->changes, kMaxRecorded)), now);
    Json said = Json::Array{};
    for (const std::string &w : made->warnings) said.push(w);
    return {200, Json().set("serial", made->serial).set("file", made->json).set("signature", made->signature).set("warnings", std::move(said)).set("ok", true)};
}
