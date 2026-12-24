#include "CertCommand.h"
#include "TrustOption.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/Signers.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/SigningKey.h"

#include <algorithm>
#include <iostream>
#include <map>

using namespace updraft;
using base::CommandLine;
using base::Crypto;
using base::Fs;
using base::Text;
using base::Time;
using certs::Certificate;
using certs::Issuer;
using certs::Request;
using certs::TrustEditor;
using keys::KeyRing;
using keys::KnownFleet;
using keys::SigningKey;

namespace {

constexpr std::chrono::hours kEarly{24};   // for clocks that are behind: old computers often don't know their time zone
constexpr int kOk = 0, kFail = 1, kUsage = 2, kDays = 90, kRootDays = 3650;
const char *const kText =
    "usage: updraftctl cert root NAME [--out root.pem] [--key-out root.key]        the fleet's root; its key belongs offline, with a copy\n"
    "       updraftctl cert request ID [--out ID.csr] [--key-out FILE]             make a key of your own and ask for its certificate\n"
    "       updraftctl cert issue ID.csr --may RIGHT,... [--label TEXT] [--service] [--machine ID]...\n"
    "       updraftctl cert renew ID.csr                                           the second certificate of an account\n"
    "       updraftctl cert drop ID FINGERPRINT                                    end the one it replaces\n"
    "       updraftctl cert revoke ID                                              end an account at once, for good\n"
    "       updraftctl cert allow ID --may RIGHT,...                               change what an account may do\n"
    "       updraftctl cert two-people [ACTION,...]                                commands that need two people; none: no command does\n"
    "       updraftctl cert show FILE                                              a certificate, a request or a trust file\n"
    "Those that change the trust file take --root root.pem --root-key root.key --trust trust.json, and write it with its signature.\n"
    "Publish both files beside channels.json. RIGHT is policy, release, command:run-script, ... or commands for every command.\n";

CommandLine options()
{
    CommandLine p("updraftctl cert", "Certificates, accounts and the trust file");
    TrustOption::add(&p);
    p.add({"root-key", "file", "The root's private key", ""})
        .add({"out", "file", "root, request: where to write it", "", {"o"}})
        .add({"key-out", "file", "root, request: where to write the private key (request: default is this computer's key store)", ""})
        .add({"may", "rights", "issue, allow: what the account may do, with commas between", ""})
        .add({"label", "text", "issue: what to call it, for people", ""})
        .add({"service", "", "issue: a service, such as a build system, not a person", ""})
        .add({"machine", "id", "issue: only this machine (repeatable; default: every machine)", "", {}, true})
        .add({"days", "n", "root, issue, renew: how long it lasts (default: 3650 for the root, else 90)", ""})
        .positionals(1, 3, "root|request|issue|renew|drop|revoke|allow|two-people|show [...]");
    return p;
}

std::string day(base::TimePoint t) { return Time::toIso(t).substr(0, 10); }

} // namespace

int CertCommand::fail(const std::string &why) const { m_w.err << "error: " << why << "\n"; return kFail; }
int CertCommand::bad(const std::string &why) const { m_w.err << "error: " << why << "\n" << kText; return kUsage; }

int CertCommand::run(const std::vector<std::string> &args) { return run(args, {std::cout, std::cerr}); }

int CertCommand::run(const std::vector<std::string> &args, const World &w)
{
    CommandLine p = options();
    std::string why;
    if (!p.parse(args, &why)) { w.err << "error: " << why << "\n" << kText; return kUsage; }
    if (p.helpRequested()) { w.out << kText << "\n" << p.helpText(); return kOk; }
    using Verb = int (CertCommand::*)() const;
    static const std::map<std::string, Verb> kVerbs{{"root", &CertCommand::root}, {"request", &CertCommand::request}, {"issue", &CertCommand::issue}, {"renew", &CertCommand::renew},
                                                    {"drop", &CertCommand::drop}, {"revoke", &CertCommand::revoke}, {"allow", &CertCommand::allow}, {"two-people", &CertCommand::twoPeople},
                                                    {"show", &CertCommand::show}};
    const auto verb = kVerbs.find(p.positional()[0]);
    if (verb == kVerbs.end()) { w.err << kText; return kUsage; }
    return (CertCommand(p, w).*verb->second)();
}

// ---- making keys --------------------------------------------------------------------------------------------------------

std::optional<Issuer::Validity> CertCommand::validity(int days, std::string *why) const
{
    std::int64_t n = days;
    if (m_p.isSet("days") && (!Text::toInt64(m_p.value("days"), &n) || n < 1 || n > 2 * kRootDays)) { *why = "--days takes a number of days"; return std::nullopt; }
    const auto from = std::chrono::floor<std::chrono::seconds>(Time::now()) - kEarly;
    return Issuer::Validity{from, from + kEarly + std::chrono::hours(24 * n)};
}

int CertCommand::root() const
{
    const std::string name = word(1), out = m_p.isSet("out") ? m_p.value("out") : "root.pem", keyOut = m_p.isSet("key-out") ? m_p.value("key-out") : "root.key";
    std::string why;
    const auto v = validity(kRootDays, &why);
    if (name.empty() || !v) return bad(why.empty() ? "root needs the fleet's name" : why);
    for (const std::string &f : {out, keyOut}) if (Fs::existsAny(f)) return fail(f + " is there already; it is left as it is");
    const auto pair = Crypto::generateKeyPair();
    const auto c = Issuer::makeRoot(name, pair.secretKey, *v, &why);
    if (!c) return fail(why);
    if (!Fs::writeFileAtomic(keyOut, Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private, &why) || !Fs::writeFileAtomic(out, c->pem(), Fs::Access::KeepOrShared, &why)) return fail(why);
    m_w.out << "root certificate: " << out << ", until " << day(c->until()) << ". Every machine and console gets this file\n"
            << "its private key: " << keyOut << ". Keep it offline, with a copy: whoever has it decides everything, and without it nobody can add or renew an account\n";
    return kOk;
}

// The key a request is for: a file's, a new one in this computer's store, or the one saved that waits already.
std::optional<std::string> CertCommand::ownKey(std::string *why) const
{
    const auto pair = Crypto::generateKeyPair();
    if (m_p.isSet("key-out")) {
        if (Fs::existsAny(m_p.value("key-out"))) { *why = m_p.value("key-out") + " is there already; it is left as it is"; return std::nullopt; }
        return Fs::writeFileAtomic(m_p.value("key-out"), Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private, why) ? std::optional(pair.secretKey) : std::nullopt;
    }
    KeyRing &ring = KeyRing::shared();
    if (!ring.lasting()) { *why = "this computer has no secret store for the key: say where to write it with --key-out FILE"; return std::nullopt; }
    // Asked again before there was a certificate: the same key, so that a request on its way stays good.
    const auto active = ring.signer(), next = ring.next();
    const auto waits = next ? next : active && !KnownFleet::shared().holder(active->publicKey) ? active : std::nullopt;
    if (waits) {
        auto l = ring.secretOf(waits->publicKey);
        if (!l.ok()) *why = l.error;
        return l.ok() ? std::optional(l.key) : std::nullopt;
    }
    const bool saved = active ? ring.addNext(pair.secretKey, why) : ring.add(pair.secretKey, why);
    return saved ? std::optional(pair.secretKey) : std::nullopt;
}

int CertCommand::request() const
{
    const std::string id = word(1), out = m_p.isSet("out") ? m_p.value("out") : id + ".csr";
    if (!Account::validId(id)) return bad("request needs an account's id: lower-case letters, digits, '-', '_' and '.'");
    std::string why;
    const auto key = ownKey(&why);
    if (!key) return fail(why);
    const std::string pem = Request::make(id, *key);
    if (pem.empty() || !Fs::writeFileAtomic(out, pem, Fs::Access::KeepOrShared, &why)) return fail(why.empty() ? "the request could not be made" : why);
    m_w.out << "wrote " << out << " for key " << KeyFingerprint::shortForm(KeyFingerprint::of(SigningKey::publicKeyOf(*key))) << ". It holds no secret: give it to whoever has the root\n"
            << "the private key is in " << (m_p.isSet("key-out") ? m_p.value("key-out") : KeyRing::shared().where()) << "\n";
    return kOk;
}

// ---- the trust file -----------------------------------------------------------------------------------------------------

std::vector<std::string> CertCommand::rights(std::string *why) const
{
    std::vector<std::string> out;
    for (const std::string &part : Text::split(m_p.value("may"), ',')) {
        const std::string r = Text::trimmed(part);
        if (r == "commands") {
            for (const auto &e : fleet::Rights::table()) if (e.person) out.push_back(fleet::Rights::of(e.action));
            continue;
        }
        const bool command = r.starts_with("command:"), known = command ? fleet::CommandCodec::actionFromName(r.substr(8)).has_value() : Right::known(r);
        if (!known) { *why = "\"" + r + "\" is not a right"; return {}; }
        out.push_back(r);
    }
    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());
    if (out.empty()) *why = "say what the account may do: --may release,policy,command:install";
    return out;
}

std::optional<Request> CertCommand::readRequest(std::string *why) const
{
    if (word(1).empty()) { *why = "name the request file"; return std::nullopt; }
    const auto pem = Fs::readFile(word(1), Certificate::kMaxPem, why);
    return pem ? Request::parse(*pem, why) : std::nullopt;
}

std::optional<TrustEditor> CertCommand::editor(std::string *why) const
{
    for (const char *need : {"root", "root-key", "trust"}) if (!m_p.isSet(need)) { *why = std::string("this needs --") + need + " FILE"; return std::nullopt; }
    const auto pem = Fs::readFile(m_p.value("root"), Certificate::kMaxPem, why);
    auto root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;
    if (!root) return std::nullopt;
    auto key = SigningKey::load(keys::KeyRef::file(m_p.value("root-key")));
    if (!key.ok()) { *why = key.error; return std::nullopt; }
    auto issuer = Issuer::with(std::move(*root), std::move(key.key), why);
    if (!issuer) return std::nullopt;
    const std::string file = m_p.value("trust");
    if (!Fs::existsAny(file)) return TrustEditor::open(std::move(*issuer), {}, {}, why);
    const auto json = Fs::readFile(file, TrustFile::kMaxBytes, why), sig = json ? Fs::readFile(file + ".sig", Signatures::kMaxBytes, why) : std::nullopt;
    auto e = sig ? TrustEditor::open(std::move(*issuer), *json, *sig, why) : std::nullopt;
    if (!e) *why = file + ": " + *why;
    return e;
}

int CertCommand::save(TrustEditor &e, const std::string &said) const
{
    std::string why;
    const auto s = e.finish(Time::now(), &why);
    const std::string file = m_p.value("trust");
    if (!s || !Fs::writeFileAtomic(file, s->json, Fs::Access::KeepOrShared, &why) || !Fs::writeFileAtomic(file + ".sig", s->signature, Fs::Access::KeepOrShared, &why)) return fail(why);
    for (const std::string &w : e.file().warnings(Time::now())) m_w.err << "warning: " << w << "\n";
    m_w.out << said << "\n" << "wrote " << file << " (+ .sig), serial " << e.file().serial << ". Publish both beside channels.json; until then nothing changes for the machines\n";
    return kOk;
}

int CertCommand::issue() const
{
    std::string why;
    const auto request = readRequest(&why);
    const auto may = request ? rights(&why) : std::vector<std::string>();
    const auto v = validity(kDays, &why);
    if (!request || may.empty() || !v) return bad(why);
    auto e = editor(&why);
    if (!e) return fail(why);
    const TrustEditor::Entry who{m_p.isSet("service") ? Account::Kind::Service : Account::Kind::Person, m_p.value("label"), may, m_p.values("machine")};
    if (why = e->add(*request, who, *v); !why.empty()) return fail(why);
    return save(*e, "issued a certificate to " + request->name() + ", until " + day(v->until));
}

int CertCommand::renew() const
{
    std::string why;
    const auto request = readRequest(&why);
    const auto v = validity(kDays, &why);
    if (!request || !v) return bad(why);
    auto e = editor(&why);
    if (!e) return fail(why);
    if (why = e->renew(*request, *v); !why.empty()) return fail(why);
    return save(*e, request->name() + " has a new certificate, until " + day(v->until) + ". The one before counts until you drop it or it ends");
}

int CertCommand::drop() const
{
    std::string why, whole;
    auto e = editor(&why);
    if (!e) return fail(why);
    const Account *a = e->file().find(word(1));
    if (!a) return fail("there is no account " + word(1));
    for (const AccountCertificate &c : a->certificates) if (word(2).size() >= 8 && c.fingerprint().starts_with(word(2))) whole = c.fingerprint();
    if (whole.empty()) return fail(a->id + " has no certificate with that key (updraftctl cert show " + m_p.value("trust") + ")");
    if (why = e->drop(a->id, whole); !why.empty()) return fail(why);
    return save(*e, "dropped " + KeyFingerprint::shortForm(whole) + " of " + word(1) + ". Sign what it signed and is still in use once more");
}

int CertCommand::revoke() const
{
    std::string why;
    auto e = editor(&why);
    if (!e) return fail(why);
    if (why = e->revoke(word(1)); !why.empty()) return fail(why);
    return save(*e, "revoked " + word(1) + ". Policies and releases it signed count no longer: sign what is still in use once more");
}

int CertCommand::allow() const
{
    std::string why;
    const auto may = rights(&why);
    if (may.empty()) return bad(why);
    auto e = editor(&why);
    if (!e) return fail(why);
    if (why = e->allow(word(1), may); !why.empty()) return fail(why);
    return save(*e, word(1) + " may now: " + Text::join(may, ", "));
}

int CertCommand::twoPeople() const
{
    std::vector<std::string> actions;
    for (const std::string &part : Text::split(word(1), ',')) {
        const std::string a = Text::trimmed(part);
        if (a.empty()) continue;
        const auto action = fleet::CommandCodec::actionFromName(a);
        if (!action) return bad("\"" + a + "\" is not a command");
        if (fleet::Rights::find(*action)->live) return bad(a + " is a live session: it can't wait for a second person");
        actions.push_back(a);
    }
    std::string why;
    auto e = editor(&why);
    if (!e) return fail(why);
    if (why = e->twoPeople(actions); !why.empty()) return fail(why);
    return save(*e, actions.empty() ? "no command needs two people" : "two people have to sign: " + Text::join(actions, ", "));
}

// ---- looking ------------------------------------------------------------------------------------------------------------

void CertCommand::print(const TrustFile &f, std::ostream &out)
{
    out << "trust file " << f.serial << ", issued " << Time::toIso(f.issued) << "\n";
    for (const Account &a : f.accounts) {
        out << "  " << a.id << (a.label.empty() ? "" : " (" + a.label + ")") << ", " << Account::kindName(a.kind) << ", " << (a.allMachines ? "every machine" : std::to_string(a.machines.size()) + " machine(s)") << "\n"
            << "    may: " << (a.may.empty() ? "nothing" : Text::join(a.may, ", ")) << "\n";
        for (const AccountCertificate &c : a.certificates)
            out << "    key " << KeyFingerprint::shortForm(c.fingerprint()) << ", " << day(c.from) << " to " << day(c.until) << (c.until <= Time::now() ? "  ENDED" : "") << "\n";
    }
    if (!f.cosign.empty()) out << "  two people sign: " << Text::join(f.cosign, ", ") << "\n";
    if (!f.revoked.empty()) out << "  revoked: " << Text::join(f.revoked, ", ") << "\n";
}

int CertCommand::show() const
{
    std::string why;
    if (word(1).empty()) return bad("show needs a file");
    const auto text = Fs::readFile(word(1), TrustFile::kMaxBytes, &why);
    if (!text) return fail(why);
    if (const auto f = TrustFile::parse(*text, nullptr)) {
        print(*f, m_w.out);
        m_w.out << "(its signature was not checked: updraftctl verify " << word(1) << ")\n";
        return kOk;
    }
    if (const auto r = Request::parse(*text, nullptr)) {
        m_w.out << "request of " << r->name() << " for key " << KeyFingerprint::of(r->key()) << "\n";
        return kOk;
    }
    const auto c = Certificate::parsePem(*text, &why);
    if (!c) return fail("neither a certificate nor a request nor a trust file: " + why);
    static const std::map<Certificate::Kind, std::string> kKinds{{Certificate::Kind::Root, "root"}, {Certificate::Kind::Service, "service"}, {Certificate::Kind::Person, "person"}, {Certificate::Kind::Machine, "machine"}};
    m_w.out << kKinds.at(c->kind()) << " certificate of " << c->name() << ", " << day(c->from()) << " to " << day(c->until()) << "\nkey " << KeyFingerprint::of(c->key()) << "\n";
    if (c->kind() == Certificate::Kind::Root) m_w.out << "\"root_certificate\": \"" << c->text() << "\"\n";
    return kOk;
}

int CertCommand::trust(const std::vector<std::string> &args, const World &w)
{
    CommandLine p("updraftctl fleet trust", "The fleet this computer works for");
    TrustOption::add(&p);
    p.add({"server", "url", "Take the newest trust file from this fleet server", ""}).positionals(0, 1, "[ROOT.pem]");
    std::string why;
    const auto fail = [&](const std::string &text) { w.err << "error: " << text << "\n"; return kFail; };
    if (!p.parse(args, &why)) { w.err << "error: " << why << "\n" << p.helpText(); return kUsage; }
    if (p.helpRequested()) { w.out << p.helpText(); return kOk; }
    if (!p.positional().empty()) {
        const auto pem = Fs::readFile(p.positional()[0], Certificate::kMaxPem, &why);
        const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;
        if (!root || !KnownFleet::shared().setRoot(*root, &why)) return fail(why);
        w.out << "this computer trusts the root of " << root->name() << ": " << KeyFingerprint::of(root->key()) << "\n";
    }
    const bool look = p.isSet("server") || p.isSet("trust") || p.positional().empty();
    if (!look) return kOk;
    const auto t = TrustOption::find(p, p.isSet("server") ? TrustOption::fromServer(p.value("server")) : TrustOption::Fetch(), &why);
    if (!t) return fail(why);
    w.out << "root " << KeyFingerprint::of(t->root()) << "\n";
    print(*t->file(), w.out);
    const auto mine = KeyRing::shared().signer();
    const auto me = mine ? KnownFleet::shared().holder(mine->publicKey) : std::nullopt;
    if (mine) w.out << (me ? "you are " + me->name() : "the key saved here belongs to no account (updraftctl cert request ID)") << "\n";
    return kOk;
}
