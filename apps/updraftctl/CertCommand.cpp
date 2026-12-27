#include "CertCommand.h"
#include "TrustOption.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/certs/ReadOut.h"
#include "updraft/fleet/Approvers.h"
#include "updraft/fleet/ApprovalMode.h"
#include "updraft/fleet/TrustReach.h"
#include "updraft/keys/KeyRing.h"
#include "updraft/keys/KnownFleet.h"
#include "updraft/keys/ApprovalKey.h"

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
using certs::ReadOut;
using certs::Renewal;
using certs::TrustEditor;
using keys::KeyRing;
using keys::KnownFleet;
using keys::ApprovalKey;

namespace
{

constexpr std::chrono::hours kEarly{ 24 }; // for clocks that are behind: old computers often don't know their time zone
constexpr int kOk = 0, kFail = 1, kUsage = 2, kDays = 90, kRootDays = 3650;
const char* const kText =
    "usage: updraftctl cert root NAME [--out root.pem] [--key-out root.key]        the fleet's root; its key belongs offline, with a copy\n"
    "       updraftctl cert request ID [--server URL | --out ID.csr] [--key-out FILE]   make a key of your own and ask for its certificate\n"
    "       updraftctl cert status [--out round.json]                              who may approve, until when, and which requests wait\n"
    "       updraftctl cert issue ID.csr --may RIGHT,... [--label TEXT] [--service | --automation] [--machine ID]...\n"
    "                                                                              --automation: approves without a person; named machines only, 30 days\n"
    "       updraftctl cert renew [ID.csr]                                         every request that proves itself, or this one\n"
    "       updraftctl cert replace ID NEW.csr                                     its key was stolen: another account in its place, at once\n"
    "       updraftctl cert drop ID FINGERPRINT                                    end a certificate that was replaced\n"
    "       updraftctl cert revoke ID                                              end an account at once, for good\n"
    "       updraftctl cert allow ID --may RIGHT,... [--machine ID]...             change what an account may do, and where\n"
    "       updraftctl cert mode central|two-people|people                         how much needs a person, as a starting point\n"
    "       updraftctl cert two-people [ACTION,...]                                commands that need two people; none: no command does\n"
    "       updraftctl cert change-root --new-root FILE --new-root-key FILE        another root; machines follow by themselves\n"
    "       updraftctl cert publish FILE --server URL                              what came back from the computer with the root\n"
    "       updraftctl cert show FILE                                              a certificate, a request or a trust file\n"
    "Those that change the trust file take --root root.pem --root-key root.key, and one of --server URL, --trust trust.json, --round FILE --out FILE.\n"
    "Where a request is asked for, its account does too, if the request waits on the server. For a key that nothing proves, issue, replace and\n"
    "renew take --fingerprint: at least the first 8 characters, as whoever made the key reads them out, not as a server shows them.\n"
    "All that is given is compared, so give the whole one where much depends on it.\n"
    "RIGHT is policy, release, command:run-script, ... or commands for every command.\n";

CommandLine options()
{
    CommandLine p("updraftctl cert", "Certificates, accounts and the trust file");
    TrustOption::add(&p);
    TrustPlace::add(&p);
    p.add({ "root-key", "file", "The root's private key", "" })
        .add(
            { "new-root", "file", "change-root: the certificate that takes over (updraftctl cert root makes one)", "" })
        .add({ "new-root-key", "file", "change-root: its private key", "" })
        .add({ "out", "file", "root, request, status, --round: where to write it", "", { "o" } })
        .add(
        {
            "key-out", "file",
            "root, request: where to write the private key (request: default is this computer's key store)", ""
        })
        .add({ "may", "rights", "issue, allow: what the account may do, with commas between", "" })
        .add({ "label", "text", "issue: what to call it, for people", "" })
        .add({ "service", "", "issue: a service, such as a build system, not a person", "" })
        .add(
        {
            "automation", "",
            "issue: a key that approves commands without a person, for the machines given and at most 30 days", ""
        })
        .add(
        {
            "machine",
            "id",
            "issue, allow: only this machine (repeatable; issue without it: every machine)",
            "",
            {},
            true
        })
        .add({ "fingerprint", "text", "issue, replace, renew: of the key, as whoever made it reads it out", "" })
        .add(
        {
            "days", "n",
            "root, issue, renew: how long it lasts (default: 3650 for the root, 30 for automation, else 90)", ""
        })
        .positionals(
            1, 3,
            "root|request|status|issue|renew|replace|drop|revoke|allow|mode|two-people|change-root|publish|show [...]");
    return p;
}

std::string day(base::TimePoint t)
{
    return Time::toIso(t).substr(0, 10);
}

int daysOf(Account::Kind k)
{
    return int(Account::lasts(k).count() / 24);
}

int daysOf(const Account& a)
{
    return int(a.nextLasts().count() / 24);
}

// What a person has to know who takes a key away: not every machine hears of it.
std::string atTheLatest(const Account* a)
{
    return !a || a->until() <= Time::now()
               ? std::string()
               : ". Machines that are off hear of it when they are back. For those that never do, the key ends on " +
                     day(a->until());
}

} // namespace

int CertCommand::fail(const std::string& why) const
{
    m_w.err << "error: " << why << "\n";
    return kFail;
}

int CertCommand::bad(const std::string& why) const
{
    m_w.err << "error: " << why << "\n" << kText;
    return kUsage;
}

int CertCommand::run(const std::vector<std::string>& args)
{
    return run(args, { std::cout, std::cerr });
}

int CertCommand::run(const std::vector<std::string>& args, const World& w)
{
    CommandLine p = options();

    std::string why;
    if (!p.parse(args, &why))
    {
        w.err << "error: " << why << "\n" << kText;
        return kUsage;
    }

    if (p.helpRequested())
    {
        w.out << kText << "\n" << p.helpText();
        return kOk;
    }

    using Verb = int (CertCommand::*)() const;

    static const std::map<std::string, Verb> kVerbs
    {
        {
            "root",
            &CertCommand::root
        },
        {
            "request",
            &CertCommand::request
        },
        {
            "issue",
            &CertCommand::issue
        },
        {
            "renew",
            &CertCommand::renew
        },
        {
            "drop",
            &CertCommand::drop
        },
        {
            "revoke",
            &CertCommand::revoke
        },
        {
            "allow",
            &CertCommand::allow
        },
        {
            "two-people",
            &CertCommand::twoPeople
        },
        {
            "show",
            &CertCommand::show
        },
        {
            "status",
            &CertCommand::status
        },
        {
            "replace",
            &CertCommand::replace
        },
        {
            "mode",
            &CertCommand::mode
        },
        {
            "change-root",
            &CertCommand::changeRoot
        },
        {
            "publish",
            &CertCommand::publish
        }
    };

    const auto verb = kVerbs.find(p.positional()[0]);

    if (verb == kVerbs.end())
    {
        w.err << kText;
        return kUsage;
    }

    return (CertCommand(p, w).*verb->second)();
}

// ---- making keys --------------------------------------------------------------------------------------------------------

std::optional<Issuer::Validity> CertCommand::validity(int days, std::string* why) const
{
    std::int64_t n = days;

    if (m_p.isSet("days") && (!Text::toInt64(m_p.value("days"), &n) || n < 1 || n > 2 * kRootDays))
    {
        *why = "--days takes a number of days";
        return std::nullopt;
    }

    const auto from = std::chrono::floor<std::chrono::seconds>(Time::now()) - kEarly;
    return Issuer::Validity
    {
        from,
        from + kEarly + std::chrono::hours(24 * n)
    };
}

int CertCommand::root() const
{
    const std::string name = word(1), out = m_p.isSet("out") ? m_p.value("out") : "root.pem",
                      keyOut = m_p.isSet("key-out") ? m_p.value("key-out") : "root.key";
    std::string why;
    const auto v = validity(kRootDays, &why);

    if (name.empty() || !v)
    {
        return bad(why.empty() ? "root needs the fleet's name" : why);
    }

    for (const std::string& f : { out, keyOut })
    {
        if (Fs::existsAny(f))
        {
            return fail(f + " is there already; it is left as it is");
        }
    }

    const auto pair = Crypto::generateKeyPair();
    const auto c = Issuer::makeRoot(name, pair.secretKey, *v, &why);

    if (!c)
    {
        return fail(why);
    }

    if (!Fs::writeFileAtomic(keyOut, Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private, &why) ||
        !Fs::writeFileAtomic(out, c->pem(), Fs::Access::KeepOrShared, &why))
    {
        return fail(why);
    }

    m_w.out
        << "root certificate: " << out << ", until " << day(c->until())
        << ". Every machine and console gets this file\n"
        << "its private key: " << keyOut
        << ". Keep it and a copy offline. Anyone who has it controls the fleet; without it no account can be added or renewed\n";
    return kOk;
}

// The key a request is for: a file's, a new one in this computer's store, or the one saved that waits already.
std::optional<std::string> CertCommand::ownKey(std::string* why) const
{
    const auto pair = Crypto::generateKeyPair();

    if (m_p.isSet("key-out"))
    {
        if (Fs::existsAny(m_p.value("key-out")))
        {
            *why = m_p.value("key-out") + " is there already; it is left as it is";
            return std::nullopt;
        }

        return Fs::writeFileAtomic(m_p.value("key-out"), Crypto::toBase64(pair.secretKey) + "\n", Fs::Access::Private,
                                   why)
                   ? std::optional(pair.secretKey)
                   : std::nullopt;
    }

    KeyRing& ring = KeyRing::shared();

    if (!ring.lasting())
    {
        *why = "this computer has no secret store for the key: say where to write it with --key-out FILE";
        return std::nullopt;
    }

    // Asked again before there was a certificate: the same key, so that a request on its way stays good.
    const auto active = ring.approver(), next = ring.next();

    const auto waits = next ? next : active && !KnownFleet::shared().holder(active->publicKey) ? active : std::nullopt;
    if (waits)
    {
        auto l = ring.secretOf(waits->publicKey);

        if (!l.ok())
        {
            *why = l.error;
        }

        return l.ok() ? std::optional(l.key) : std::nullopt;
    }

    const bool saved = active ? ring.addNext(pair.secretKey, why) : ring.add(pair.secretKey, why);
    return saved ? std::optional(pair.secretKey) : std::nullopt;
}

int CertCommand::request() const
{
    const std::string id = word(1), out = m_p.isSet("out") ? m_p.value("out") : id + ".csr";

    if (!Account::validId(id))
    {
        return bad("request needs an account's id: lower-case letters, digits, '-', '_' and '.'");
    }

    std::string why;
    const auto key = ownKey(&why);

    if (!key)
    {
        return fail(why);
    }

    // Signed with the key this account has now, if there is one: that lets it be granted with many others.
    const auto present = m_p.isSet("key-out") ? std::nullopt : KeyRing::shared().approver();
    const auto mine = present ? KnownFleet::shared().holder(present->publicKey) : std::nullopt;
    const std::string proof =
        mine && mine->id == id ? KeyRing::shared().secretOf(present->publicKey).key : std::string();
    const std::string text = Renewal::make(id, *key, proof);

    if (text.empty())
    {
        return fail("the request could not be made");
    }

    const bool leaves = m_place.onServer();

    if (leaves && !(why = m_place.leave(text)).empty())
    {
        return fail(why);
    }

    if ((!leaves || m_p.isSet("out")) && !Fs::writeFileAtomic(out, text, Fs::Access::KeepOrShared, &why))
    {
        return fail(why);
    }

    const std::string fingerprint = KeyFingerprint::of(ApprovalKey::publicKeyOf(*key));
    m_w.out << (leaves ? "left a request with " + m_p.value("server") : "wrote " + out) << " for key "
            << KeyFingerprint::shortForm(fingerprint) << ". It holds no secret"
            << (leaves ? "\n" : ": give it to whoever has the root\n")
            << (proof.empty() ? "whoever has the root asks you for this fingerprint: " + fingerprint + "\n" : "")
            << "the private key is in " << (m_p.isSet("key-out") ? m_p.value("key-out") : KeyRing::shared().where())
            << "\n";
    return kOk;
}

// ---- the trust file -----------------------------------------------------------------------------------------------------

std::vector<std::string> CertCommand::rights(std::string* why) const
{
    std::vector<std::string> out;

    for (const std::string& part : Text::split(m_p.value("may"), ','))
    {
        const std::string r = Text::trimmed(part);

        if (r == "commands")
        {
            for (const auto& e : fleet::Rights::table())
            {
                if (m_p.isSet("automation") ? e.automation : e.person)
                {
                    out.push_back(fleet::Rights::of(e.action));
                }
            }

            continue;
        }

        const bool command = r.starts_with("command:"),
                   known = command ? fleet::CommandCodec::actionFromName(r.substr(8)).has_value() : Right::known(r);
        if (!known)
        {
            *why = "\"" + r + "\" is not a right";
            return {};
        }

        out.push_back(r);
    }

    std::sort(out.begin(), out.end());
    out.erase(std::unique(out.begin(), out.end()), out.end());

    if (out.empty())
    {
        *why = "say what the account may do: --may release,policy,command:install";
    }

    return out;
}

// A file, or the account of one that waits at the place this works with.
std::optional<Renewal> CertCommand::readRequest(std::string* why) const
{
    const std::string what = word(m_p.positional()[0] == "replace" ? 2 : 1);

    if (what.empty())
    {
        *why = "name the request: its file, or its account";
        return std::nullopt;
    }

    if (Fs::existsAny(what))
    {
        const auto text = Fs::readFile(what, Renewal::kMaxBytes, why);
        return text ? Renewal::parse(*text, why) : std::nullopt;
    }

    const auto r = !m_p.isSet("trust") ? m_place.read(why) : std::nullopt;

    if (!r)
    {
        if (why->empty())
        {
            *why = "there is no request " + what;
        }

        return std::nullopt;
    }

    std::vector<Renewal> those;

    for (const Renewal& one : r->requests)
    {
        if (one.account() == what)
        {
            those.push_back(one);
        }
    }

    if (those.size() > 1)
    {
        std::erase_if(those,
                      [&](const Renewal& one)
                      {
                          return ReadOut::compare(m_p.value("fingerprint"), one.fingerprint()) != ReadOut::Says::Same;
                      });
    }

    if (those.size() == 1)
    {
        return those.front();
    }

    *why = std::none_of(r->requests.begin(), r->requests.end(),
                        [&](const Renewal& one)
                        {
                            return one.account() == what;
                        })
               ? "no request of " + what + " waits"
               : "more than one key waits as " + what +
                     ", and one may be a thief's: say which with --fingerprint, as its owner reads it out";
    return std::nullopt;
}

// The server could have put a key of its own there, and a file is only as good as the way it came.
std::string CertCommand::unproven(const Renewal& request) const
{
    if (KeyRing::shared().holds(request.fingerprint()))
    {
        return {}; // made on this computer
    }

    const auto says = ReadOut::compare(m_p.value("fingerprint"), request.fingerprint());

    if (says == ReadOut::Says::Nothing)
    {
        return "nothing proves that this key is of " + request.account() +
               ": have whoever made it read out its fingerprint, and add --fingerprint with at least the first " +
               std::to_string(ReadOut::kLeast) + " characters";
    }

    if (says != ReadOut::Says::Same)
    {
        return ReadOut::problem(says);
    }

    m_w.out << "the fingerprint fits as far as it was given. All of it: " << request.fingerprint() << "\n";
    return {};
}

std::optional<Issuer> CertCommand::issuer(const std::string& certificate, const std::string& keyFile,
                                          std::string* why) const
{
    const auto pem = Fs::readFile(certificate, Certificate::kMaxPem, why);
    auto root = pem ? Certificate::parseRoot(*pem, why) : std::nullopt;

    if (!root)
    {
        return std::nullopt;
    }

    auto key = ApprovalKey::load(keys::KeyRef::file(keyFile));

    if (!key.ok())
    {
        *why = key.error;
        return std::nullopt;
    }

    return Issuer::with(std::move(*root), std::move(key.key), why);
}

std::optional<TrustEditor> CertCommand::editor(std::string* why) const
{
    for (const char* need : { "root", "root-key" })
    {
        if (!m_p.isSet(need))
        {
            *why = std::string("this needs --") + need + " FILE";
            return std::nullopt;
        }
    }

    auto root = issuer(m_p.value("root"), m_p.value("root-key"), why);
    auto from = root ? m_place.read(why) : std::nullopt;

    if (!from)
    {
        return std::nullopt;
    }

    m_from = std::move(*from);
    // What this computer has seen is the measure, if it is this fleet it knows: an older file may leave out that somebody was revoked.
    const Trust given = Certificate::trustIn(root->certificate());
    const std::string& key = given.root();
    Trust seen = KnownFleet::shared().trust();
    Trust after = seen;

    if (!m_from.json.empty())
    {
        after.take(m_from.json, m_from.signature, why, m_from.roots);
    }

    why->clear();
    const bool ours = !seen.root().empty() && (seen.root() == key || seen.home() == key || after.root() == key);
    auto e = m_from.edit(std::move(*root), ours ? seen : given, why);

    if (!e && m_p.isSet("trust") && !m_place.onServer() && !m_p.isSet("round"))
    {
        *why = m_p.value("trust") + ": " + *why;
    }

    return e;
}

int CertCommand::save(TrustEditor& e, const std::string& said, const std::string& roots) const
{
    std::string why, next;
    const auto s = e.finish(Time::now(), &why);

    if (!s)
    {
        return fail(why);
    }

    const std::string& chain = roots.empty() ? m_from.roots : roots;

    if (why = m_place.write(m_from, *s, chain, &next); !why.empty())
    {
        return fail(why);
    }

    KnownFleet::shared().take(s->json, s->signature, &why, chain); // the newest this computer knows of from now on

    for (const std::string& w : e.file().warnings(Time::now()))
    {
        m_w.err << "warning: " << w << "\n";
    }

    m_w.out << said << "\ntrust file " << e.file().serial << ": " << next << "\n";
    return kOk;
}

int CertCommand::issue() const
{
    std::string why;
    const auto request = readRequest(&why);
    const auto may = request ? rights(&why) : std::vector<std::string>();

    if (m_p.isSet("service") && m_p.isSet("automation"))
    {
        return bad("--service or --automation, not both");
    }

    const auto kind = m_p.isSet("service")      ? Account::Kind::Service
                      : m_p.isSet("automation") ? Account::Kind::Automation
                                                : Account::Kind::Person;
    const auto v = validity(daysOf(kind), &why);

    if (!request || may.empty() || !v)
    {
        return bad(why);
    }

    if (why = unproven(*request); !why.empty())
    {
        return fail(why);
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const TrustEditor::Entry who
    {
        kind,
        m_p.value("label"),
        may,
        m_p.values("machine")
    };

    if (why = e->add(request->request(), who, *v); !why.empty())
    {
        return fail(why);
    }

    return save(*e, "issued a certificate to " + request->account() + ", until " + day(v->until));
}

int CertCommand::renewOne() const
{
    std::string why;
    const auto request = readRequest(&why);

    if (!request)
    {
        return bad(why);
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const Account* there = e->file().find(request->account());
    const auto v = validity(there ? daysOf(*there) : kDays, &why);

    if (!v)
    {
        return bad(why);
    }

    const int kept = e->keepReleasesOf(request->account(), m_from.releases);
    std::vector<Renewal> waiting{ *request }; // and what waits beside it: another key in its name is a rival

    for (const Renewal& r : m_from.requests)
    {
        if (r.fingerprint() != request->fingerprint())
        {
            waiting.push_back(r);
        }
    }

    if (ReadOut::needed(Renewal::states(waiting, e->file()).front()))
    {
        if (why = unproven(*request); !why.empty())
        {
            return fail(why);
        }
    }

    if (why = request->provenBy(e->file()) ? e->renew(*request, *v) : e->renew(request->request(), *v); !why.empty())
    {
        return fail(why);
    }

    return save(*e, request->account() + " has a new certificate, until " + day(v->until) +
                        ". The one before counts until it ends or you drop it" +
                        (kept ? "; " + std::to_string(kept) + " release(s) stay good after that" : ""));
}

int CertCommand::renew() const
{
    if (!word(1).empty())
    {
        return renewOne();
    }

    std::string why;
    const auto v = validity(kDays, &why);

    if (!v)
    {
        return bad(why);
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const auto done = m_from.renewAll(&*e, *v);

    for (const std::string& r : done.refused)
    {
        m_w.err << "not renewed: " << r << "\n";
    }

    if (m_from.leftOut > 0)
    {
        m_w.err << "warning: " << m_from.leftOut
                << " release(s) were too many to look at: approve them again before the old certificates end\n";
    }

    if (done.renewed.empty())
    {
        m_w.out << "every request needs a review first (updraftctl cert status)\n";
        return done.refused.empty() ? kOk : kFail;
    }

    return save(*e, "renewed until " + day(v->until) + ": " + Text::join(done.renewed, ", ") +
                        (done.kept ? "; " + std::to_string(done.kept) + " release(s) stay good" : ""));
}

int CertCommand::replace() const
{
    std::string why;
    const auto request = readRequest(&why);

    if (!request)
    {
        return bad(why);
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    if (why = unproven(*request); !why.empty())
    {
        return fail(why);
    }

    const Account* old = e->file().find(word(1));
    const auto v = validity(old ? daysOf(*old) : kDays, &why);

    if (!v)
    {
        return bad(why);
    }

    const int gone = e->forgetReleasesOf(word(1), m_from.releases);
    const std::string end = atTheLatest(old);

    if (why = e->replace(word(1), request->request(), *v); !why.empty())
    {
        return fail(why);
    }

    return save(
        *e, word(1) + " is revoked, and " + request->account() + " has its rights, until " + day(v->until) + ". What " +
                word(1) + " approved is no longer valid: review what is still in use and approve it again" +
                (gone ? " (" + std::to_string(gone) + " release(s) had outlived a certificate; those too)" : "") + end);
}

int CertCommand::changeRoot() const
{
    std::string why;

    for (const char* need : { "new-root", "new-root-key" })
    {
        if (!m_p.isSet(need))
        {
            return bad(std::string("this needs --") + need + " FILE");
        }
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    auto next = issuer(m_p.value("new-root"), m_p.value("new-root-key"), &why);

    if (!next)
    {
        return fail(why);
    }

    RootChain chain;

    if (!m_from.roots.empty())
    {
        auto have = RootChain::parse(m_from.roots, &why);

        if (!have)
        {
            return fail("roots.json: " + why);
        }

        chain = std::move(*have);
    }

    const std::string name = next->certificate().name();

    if (why = e->changeRoot(std::move(*next), &chain); !why.empty())
    {
        return fail(why);
    }

    return save(
        *e,
        "the root is now " + name +
            ". Machines follow it by themselves. Set up new ones with its certificate, and keep the old key safe: machines that know only the old root still trust it",
        chain.dump());
}

int CertCommand::mode() const
{
    std::string why;
    const auto to = fleet::ApprovalMode::parse(word(1));

    if (!to)
    {
        return bad("mode takes central, two-people or people");
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const auto change = fleet::ApprovalMode::change(*to, e->file());

    for (const auto& [id, may] : change.may)
    {
        if (why = e->allow(id, may); !why.empty())
        {
            return fail(why);
        }

        m_w.out << id << " may now: " << (may.empty() ? "nothing" : Text::join(may, ", ")) << "\n";
    }

    if (why = e->twoPeople(change.needsTwo); !why.empty())
    {
        return fail(why);
    }

    return save(
        *e, "mode " + word(1) +
                (change.needsTwo.empty() ? "" : ". Two people have to approve: " + Text::join(change.needsTwo, ", ")));
}

int CertCommand::publish() const
{
    std::string why;

    if (word(1).empty() || !m_place.onServer())
    {
        return bad("publish needs a file and --server URL");
    }

    const auto text = Fs::readFile(word(1), certs::RenewalRound::kMaxBytes, &why);
    const auto o = text ? base::Json::parse(*text, &why) : std::nullopt;

    if (!o)
    {
        return fail(why);
    }

    if (why = m_place.send(*o); !why.empty())
    {
        return fail(why);
    }

    m_w.out << "published on " << m_p.value("server") << "\n";
    return kOk;
}

int CertCommand::status() const
{
    std::string why;
    const auto r = m_place.read(&why);

    if (!r)
    {
        return fail(why);
    }

    if (m_p.isSet("out"))
    {
        if (!Fs::writeFileAtomic(m_p.value("out"), r->toJson().dump() + "\n", Fs::Access::KeepOrShared, &why))
        {
            return fail(why);
        }

        m_w.out << "wrote " << m_p.value("out")
                << ". It holds no secret. Where the root is: updraftctl cert renew --round " << m_p.value("out")
                << " --out answer.json --root root.pem --root-key root.key\n";
        return kOk;
    }

    const auto file = TrustFile::parse(r->json, &why);

    if (!r->json.empty() && !file)
    {
        return fail("the trust file there can't be read: " + why);
    }

    if (file)
    {
        print(*file, m_w.out);
    }
    else
    {
        m_w.out << "no trust file yet\n";
    }

    if (file && m_place.onServer())
    {
        printReach(file->serial);
    }

    static const std::map<Renewal::State, std::string> kSay
    {
        {
            Renewal::State::Ready,
            "proven, `cert renew` takes it"
        },
        {
            Renewal::State::Granted,
            "granted"
        },
        {
            Renewal::State::Alone,
            "proven, of automation: `cert renew` with its key, if it is still needed"
        },
        {
            Renewal::State::NewAccount,
            "a new account: have its owner read out the fingerprint, then `cert issue` with --fingerprint"
        },
        {
            Renewal::State::NoProof,
            "NOT proven: have its owner read out the fingerprint, then `cert renew` with --fingerprint"
        },
        {
            Renewal::State::Rival,
            "ANOTHER KEY is asked for in the same name, and one may be a thief's: have its owner read out the fingerprint, then `cert renew` or `cert issue` with --fingerprint"
        }
    };

    const auto states = Renewal::states(r->requests, file.value_or(TrustFile()));
    for (std::size_t i = 0; i < states.size(); ++i)
    {
        m_w.out << "  waits: " << r->requests[i].account() << ", key ending in "
                << ReadOut::tail(r->requests[i].fingerprint()) << "\n    " << kSay.at(states[i]) << "\n";
    }

    return kOk;
}

// Who still has an older one goes on trusting what was revoked since.
void CertCommand::printReach(std::int64_t serial) const
{
    std::string why;
    const auto machines = m_place.machines(&why);

    if (!machines)
    {
        m_w.err << "warning: which machines have it is not known: " << why << "\n";
        return;
    }

    const auto reach = fleet::TrustReach::of(*machines, serial);
    m_w.out << "  " << reach.text() << "\n";

    for (const auto& l : reach.late)
    {
        m_w.out << "    " << l.name << " (" << l.machine << "): " << l.text()
                << (l.lastSeen.empty() ? "" : ", seen " + l.lastSeen) << "\n";
    }
}

int CertCommand::drop() const
{
    std::string why, whole;
    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const Account* a = e->file().find(word(1));

    if (!a)
    {
        return fail("there is no account " + word(1));
    }

    for (const AccountCertificate& c : a->certificates)
    {
        if (word(2).size() >= 8 && c.fingerprint().starts_with(word(2)))
        {
            whole = c.fingerprint();
        }
    }

    if (whole.empty())
    {
        return fail(a->id + " has no certificate with that key (updraftctl cert show " + m_p.value("trust") + ")");
    }

    if (why = e->drop(a->id, whole); !why.empty())
    {
        return fail(why);
    }

    return save(*e, "dropped " + KeyFingerprint::shortForm(whole) + " of " + word(1) +
                        ". Approve what it approved and is still in use once more");
}

int CertCommand::revoke() const
{
    std::string why;
    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    const std::string end = atTheLatest(e->file().find(word(1)));

    if (why = e->revoke(word(1)); !why.empty())
    {
        return fail(why);
    }

    return save(*e, "revoked " + word(1) +
                        ". Policies and releases it approved are now invalid: approve those still in use again" + end);
}

int CertCommand::allow() const
{
    std::string why;
    const auto may = rights(&why);

    if (may.empty())
    {
        return bad(why);
    }

    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    if (why = e->allow(word(1), may); !why.empty())
    {
        return fail(why);
    }

    if (m_p.isSet("machine"))
    {
        if (why = e->reach(word(1), m_p.values("machine")); !why.empty())
        {
            return fail(why);
        }
    }

    return save(*e, word(1) + " may now: " + Text::join(may, ", "));
}

int CertCommand::twoPeople() const
{
    std::vector<std::string> actions;

    for (const std::string& part : Text::split(word(1), ','))
    {
        const std::string a = Text::trimmed(part);

        if (a.empty())
        {
            continue;
        }

        const auto action = fleet::CommandCodec::actionFromName(a);

        if (!action)
        {
            return bad("\"" + a + "\" is not a command");
        }

        if (fleet::Rights::find(*action)->live)
        {
            return bad(a + " is a live session: it can't wait for a second person");
        }

        actions.push_back(a);
    }

    std::string why;
    auto e = editor(&why);

    if (!e)
    {
        return fail(why);
    }

    if (why = e->twoPeople(actions); !why.empty())
    {
        return fail(why);
    }

    return save(*e, actions.empty() ? "no command needs two people"
                                    : "two people have to approve: " + Text::join(actions, ", "));
}

// ---- looking ------------------------------------------------------------------------------------------------------------

void CertCommand::print(const TrustFile& f, std::ostream& out)
{
    out << "trust file " << f.serial << ", issued " << Time::toIso(f.issued) << "\n";

    for (const Account& a : f.accounts)
    {
        out << "  " << a.id << (a.label.empty() ? "" : " (" + a.label + ")") << ", " << Account::kindName(a.kind)
            << ", " << (a.allMachines ? "every machine" : std::to_string(a.machines.size()) + " machine(s)") << "\n"
            << "    may: " << (a.may.empty() ? "nothing" : Text::join(a.may, ", ")) << "\n";

        for (const AccountCertificate& c : a.certificates)
        {
            out << "    key " << KeyFingerprint::shortForm(c.fingerprint()) << ", " << day(c.from) << " to "
                << day(c.until) << (c.until <= Time::now() ? "  ENDED" : "") << "\n";
        }
    }

    if (!f.twoPersonActions.empty())
    {
        out << "  two people approve: " << Text::join(f.twoPersonActions, ", ") << "\n";
    }

    if (!f.revoked.empty())
    {
        out << "  revoked: " << Text::join(f.revoked, ", ") << "\n";
    }
}

int CertCommand::show() const
{
    std::string why;

    if (word(1).empty())
    {
        return bad("show needs a file");
    }

    const auto text = Fs::readFile(word(1), TrustFile::kMaxBytes, &why);

    if (!text)
    {
        return fail(why);
    }

    if (const auto f = TrustFile::parse(*text, nullptr))
    {
        print(*f, m_w.out);
        m_w.out << "(its signature was not checked: updraftctl verify " << word(1) << ")\n";
        return kOk;
    }

    if (const auto r = Renewal::parse(*text, nullptr))
    {
        m_w.out << "request of " << r->account() << " for a key ending in " << ReadOut::tail(r->fingerprint())
                << (r->hasProof() ? ", approved with a key it has" : "") << "\n";
        return kOk;
    }

    const auto c = Certificate::parsePem(*text, &why);

    if (!c)
    {
        return fail("neither a certificate nor a request nor a trust file: " + why);
    }

    static const std::map<Certificate::Kind, std::string> kKinds
    {
        {
            Certificate::Kind::Root,
            "root"
        },
        {
            Certificate::Kind::Service,
            "service"
        },
        {
            Certificate::Kind::Person,
            "person"
        },
        {
            Certificate::Kind::Machine,
            "machine"
        },
        {
            Certificate::Kind::Automation,
            "automation"
        }
    };

    m_w.out << kKinds.at(c->kind()) << " certificate of " << c->name() << ", " << day(c->from()) << " to "
            << day(c->until()) << "\nkey " << KeyFingerprint::of(c->key()) << "\n";

    if (c->kind() == Certificate::Kind::Root)
    {
        m_w.out << "\"root_certificate\": \"" << c->text() << "\"\n";
    }

    return kOk;
}

int CertCommand::trust(const std::vector<std::string>& args, const World& w)
{
    CommandLine p("updraftctl fleet trust", "The fleet this computer works for");
    TrustOption::add(&p);
    p.add({ "server", "url", "Take the newest trust file from this fleet server", "" }).positionals(0, 1, "[ROOT.pem]");
    std::string why;
    const auto fail = [&](const std::string& text)
    {
        w.err << "error: " << text << "\n";
        return kFail;
    };

    if (!p.parse(args, &why))
    {
        w.err << "error: " << why << "\n" << p.helpText();
        return kUsage;
    }

    if (p.helpRequested())
    {
        w.out << p.helpText();
        return kOk;
    }

    if (!p.positional().empty())
    {
        const auto pem = Fs::readFile(p.positional()[0], Certificate::kMaxPem, &why);
        const auto root = pem ? Certificate::parseRoot(*pem, &why) : std::nullopt;

        if (!root || !KnownFleet::shared().setRoot(*root, &why))
        {
            return fail(why);
        }

        w.out << "this computer trusts the root of " << root->name() << ": " << KeyFingerprint::of(root->key()) << "\n";
    }

    const bool look = p.isSet("server") || p.isSet("trust") || p.positional().empty();
    if (!look)
    {
        return kOk;
    }

    const auto t = TrustOption::find(
        p, p.isSet("server") ? TrustOption::fromServer(p.value("server")) : TrustOption::Fetch(), &why);

    if (!t)
    {
        return fail(why);
    }

    w.out << "root " << KeyFingerprint::of(t->root()) << "\n";
    print(*t->file(), w.out);

    const auto mine = KeyRing::shared().approver();
    const auto me = mine ? KnownFleet::shared().holder(mine->publicKey) : std::nullopt;
    if (mine)
    {
        w.out << (me ? "you are " + me->name()
                     : "the key saved here belongs to no account (updraftctl cert request ID)")
              << "\n";
    }

    return kOk;
}
