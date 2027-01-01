#include "ServerApprover.h"

#include "updraft/base/Crypto.h"
#include "updraft/fleet/Rights.h"
#include "updraft/keys/ApprovalKey.h"
#include "updraft/keys/KeyRef.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Signatures.h"
#include "updraft/publish/CatalogChanges.h"
#include "updraft/publish/PolicyChanges.h"
#include "updraft/publish/PolicyEditor.h"

#include <algorithm>
#include <iostream>

using updraft::Account;
using updraft::AccountCertificate;
using updraft::DocumentKind;
using updraft::KeyFingerprint;
using updraft::Right;
using updraft::TrustFile;
using updraft::base::Crypto;
using updraft::base::Time;
using updraft::keys::SavedKey;
using updraft::keys::ApprovalKey;
using updraft::publish::CatalogChanges;
using updraft::publish::CatalogEditor;
using updraft::publish::Destination;
using updraft::publish::PolicyChanges;
using updraft::publish::PolicyEditor;
using updraft::publish::PolicyFile;
using updraft::publish::PolicyPublisher;

namespace
{

using Rule = updraft::accounts::RateLimiter::Rule;
const Rule kPerPerson
{
    20,
    std::chrono::seconds(30)
};
const Rule kForAll
{
    60,
    std::chrono::seconds(15)
};
constexpr std::size_t kMaxRecorded = 400;

}

std::string ServerApprover::problem(const Options& o, const std::string& updates, const std::string& rootFile)
{
    if (!o.on())
    {
        return {};
    }

    if (o.account.empty() || o.keys.empty())
    {
        return "the approver needs both an account and a folder for its keys (--approve-as, --approval-keys)";
    }

    if (updates.empty() || rootFile.empty())
    {
        return "the approver needs --updates, where it publishes, and --root, which says what it may do";
    }

    if (!Account::validId(o.account))
    {
        return "'" + o.account + "' can't be the name of an account";
    }

    return OwnKey::apart(o.keys, updates)
               ? std::string()
               : "the approver's keys must not lie in the folder that is handed out, nor around it";
}

bool ServerApprover::start(const Options& o, const std::string& updates, TimePoint now, std::string* err)
{
    if (*err = problem(o, updates, m_trust.hasRoot() ? "root" : ""); !err->empty())
    {
        return false;
    }

    if (!o.on())
    {
        return true;
    }

    m_updates = updates;

    if (!m_key.start(o, now, err))
    {
        return false;
    }

    tick(now);
    std::cerr << OwnKey::toCompare(waiting());
    return true;
}

PolicyPublisher ServerApprover::folder() const
{
    Destination to;
    to.kind = Destination::Kind::Folder;
    to.folder = m_updates;

    return PolicyPublisher(to, {});
}

// What it publishes for people: a kind of document, what gives the right to approve it, and how changes to one are
// made.
struct ServerApprover::Paper
{
    struct Made
    {
        std::string json;
        std::string signature;
        std::int64_t serial = 0;
        std::string changes;
        std::vector<std::string> warnings;

        // what whoever asked for it is told
        Json told() const
        {
            Json said = Json::Array{};

            for (const std::string& warning : warnings)
            {
                said.push(warning);
            }

            return Json()
                .set("serial", serial)
                .set("file", json)
                .set("signature", signature)
                .set("warnings", std::move(said))
                .set("ok", true);
        }
    };

    DocumentKind kind;
    const char* right;
    const char* name;
    const char* recordedAs;
    updraft::base::Result<PolicyFile> (*current)(const PolicyPublisher&);
    PolicyPublisher::Outcome (*publish)(const PolicyPublisher&, const PolicyFile&, const updraft::Trust&);
    // From the one that is there, "" for none; *status: what to answer when it can't be made.
    std::optional<Made> (*make)(const std::string& there, const Json& changes, const std::string& key,
                                const updraft::Trust&, TimePoint now, std::string* why, int* status);

    static const Paper& policy();
    static const Paper& catalog();
};

const ServerApprover::Paper& ServerApprover::Paper::policy()
{
    static const Paper paper
    {
        DocumentKind::Policy,
        Right::kPolicy,
        "policy",
        "policy-signed",
        [](const PolicyPublisher& f)
        {
            return f.current();
        },
        [](const PolicyPublisher& f, const PolicyFile& file, const updraft::Trust& trust)
        {
            return f.publish(file, trust);
        },
        [](const std::string& there, const Json& list, const std::string& key,
           const updraft::Trust& trust, TimePoint now, std::string* why,
           int* status) -> std::optional<Made>
        {
            auto editor = PolicyEditor::parse(there);

            if (!editor)
            {
                *why = editor.error().message;
                *status = 409;

                return std::nullopt;
            }

            Made made;
            const auto changes = PolicyChanges::parse(list, why);

            if (!changes || !(*why = changes->unproven(trust, now)).empty() ||
                !(*why = changes->apply(&*editor, &made.warnings)).empty())
            {
                return std::nullopt;
            }

            const auto done = editor->finish(key, why, now);

            if (!done)
            {
                return std::nullopt;
            }

            made.json = done->json;
            made.signature = done->signature;
            made.serial = done->serial;
            made.changes = changes->describe();
            return made;
        }
    };

    return paper;
}

const ServerApprover::Paper& ServerApprover::Paper::catalog()
{
    static const Paper paper
    {
        DocumentKind::Catalog,
        Right::kSoftware,
        "catalogue",
        "catalog-signed",
        [](const PolicyPublisher& f)
        {
            return f.catalog();
        },
        [](const PolicyPublisher& f, const PolicyFile& file, const updraft::Trust& trust)
        {
            return f.publishCatalog(file, trust);
        },
        [](const std::string& there, const Json& list, const std::string& key, const updraft::Trust& trust,
           TimePoint now, std::string* why, int* status) -> std::optional<Made>
        {
            auto editor = CatalogEditor::parse(there);

            if (!editor)
            {
                *why = editor.error().message;
                *status = 409;

                return std::nullopt;
            }

            const auto changes = CatalogChanges::parse(list, why);

            if (!changes || !(*why = changes->apply(&*editor, trust, now)).empty())
            {
                return std::nullopt;
            }

            const auto done = editor->finish(key, why, now);

            return done ? std::optional(Made
            {
                done->json,
                done->signature,
                done->serial,
                changes->describe(),
                {}
            })
                        : std::nullopt;
        }
    };

    return paper;
}

void ServerApprover::tick(TimePoint now)
{
    if (!on())
    {
        return;
    }

    m_problem.clear();
    m_key.tick(now);

    if (!m_key.account())
    {
        return;
    }

    for (const Paper* paper : { &Paper::policy(), &Paper::catalog() })
    {
        approveAgain(*paper, now);
    }
}

// A policy ends with the certificate that approved it, and so does a catalogue. One this server approved with an
// earlier key of its own, and that still counts, is approved once more with the present one: the same words, the next
// number. So is one whose own date is near.
void ServerApprover::approveAgain(const Paper& paper, TimePoint now)
{
    const updraft::Trust& trust = m_trust.now();
    const auto active = m_key.active();
    const auto there = paper.current(folder());

    if (!there || there->json.empty() || !trust.approvalProblem(paper.right, active->publicKey, now).empty())
    {
        return;
    }

    if (!trust.vouched(paper.kind, paper.right, there->json, there->signature, now).empty())
    {
        return;
    }

    const auto signatures = updraft::Signatures::parse(there->signature, nullptr);

    const auto by = [&](const SavedKey& k)
    {
        const auto hasKey = [&](const updraft::Signature& s)
        {
            return s.key == KeyFingerprint::of(k.publicKey);
        };

        return std::ranges::any_of(signatures->list, hasKey);
    };

    const auto all = m_key.all();
    const bool ending = PolicyEditor::renewalDue(there->json, now);
    if ((by(*active) && !ending) || std::ranges::none_of(all, by))
    {
        return; // current, or a person's
    }

    const auto key = m_key.secret();
    int status = 0;
    const auto done = key.ok() ? paper.make(there->json, Json(Json::Array{ Json().set("do", "resign") }), key.key,
                                            trust, now, &m_problem, &status)
                               : std::nullopt;

    if (!done)
    {
        return;
    }

    if (const std::string why = paper.publish(folder(), { done->json, done->signature }, trust).why; !why.empty())
    {
        m_problem = why;
        return;
    }

    m_audit.changed(paper.recordedAs, m_key.account()->id,
                    Json()
                        .set("serial", done->serial)
                        .set("changes", by(*active) ? "approve again (it was about to expire)"
                                                    : "approve again (its own key was renewed)"),
                    now);
}

ServerApprover::Json ServerApprover::state(TimePoint now) const
{
    if (!on())
    {
        return Json();
    }

    return m_key.state(m_problem.empty() && m_key.account()
                           ? m_trust.now().approvalProblem(Right::kPolicy, m_key.active()->publicKey, now)
                           : m_problem);
}

ServerApprover::Answer ServerApprover::replace(const std::string& newId, TimePoint now)
{
    if (!on())
    {
        return { 409, Json().set("message", "This server has no approver (--approve-as).") };
    }

    Answer answer = m_key.replace(newId, now);

    if (answer.status == 200)
    {
        answer.body.set("signer", state(now));
    }

    return answer;
}

std::optional<updraft::certs::Certificate> ServerApprover::own(TimePoint now) const
{
    const auto active = m_key.active();
    const Account* me = m_key.account();

    if (!me)
    {
        return std::nullopt;
    }

    for (const AccountCertificate& c : me->certificates)
    {
        if (c.key == active->publicKey && c.from <= now && now < c.until)
        {
            return updraft::certs::Certificate::parse(c.x509, nullptr);
        }
    }

    return std::nullopt;
}

std::optional<updraft::certs::Certificate> ServerApprover::certifyMachine(const std::string& machine,
                                                                          const std::string& key,
                                                                          updraft::certs::Issuer::Validity v,
                                                                          TimePoint now) const
{
    const auto mine = own(now);
    const auto issuer = mine ? updraft::certs::Issuer::with(*mine, m_key.secret().key, nullptr) : std::nullopt;

    return issuer ? issuer->issueMachine(machine, key, v, nullptr) : std::nullopt;
}

std::optional<ServerApprover::TimePoint> ServerApprover::machinesUntil(TimePoint now) const
{
    const auto mine = own(now);

    return mine ? std::optional(mine->until()) : std::nullopt;
}

bool ServerApprover::issued(const updraft::certs::Certificate& c, TimePoint now) const
{
    const auto mine = own(now);

    return mine && c.issuedBy(*mine);
}

ServerApprover::Answer ServerApprover::refuse(int status, const std::string& why, TimePoint now)
{
    m_audit.approvalRefused(why, now);
    return { status, Json().set("message", why).set("ok", false) };
}

std::string ServerApprover::settingsProblem(updraft::SettingsSchema::Part part, const std::string& machine,
                                            TimePoint now) const
{
    const auto active = m_key.active();
    const Account* me = m_key.account();

    if (!me)
    {
        return "this server's key has no certificate";
    }

    if (!me->covers(machine))
    {
        return "this server may not decide for that machine";
    }

    return m_trust.now().approvalProblem(updraft::SettingsFile::rightFor(part), active->publicKey, now);
}

std::optional<std::string> ServerApprover::approveSettings(const updraft::SettingsFile& f, TimePoint now) const
{
    if (!settingsProblem(f.part, f.machine, now).empty())
    {
        return std::nullopt;
    }

    const auto key = m_key.secret();

    return key.ok() ? std::optional(updraft::Signatures::file(DocumentKind::Settings, f.dump(), key.key))
                    : std::nullopt;
}

updraft::VouchedServer ServerApprover::present() const
{
    const auto active = m_key.active();

    return active ? updraft::VouchedServer{ m_key.name(), active->publicKey } : updraft::VouchedServer();
}

std::optional<updraft::base::TimePoint> ServerApprover::until() const
{
    const Account* me = m_key.account();

    return me ? std::optional(me->until()) : std::nullopt;
}

std::string ServerApprover::agree(const std::string& mine, const std::string& theirs) const
{
    if (!on())
    {
        return {};
    }

    for (const std::string& secret : m_key.openingKeys())
    {
        if (secret.substr(32) == mine)
        {
            return updraft::base::Crypto::agree(secret, theirs);
        }
    }

    return {};
}

std::string ServerApprover::sayWhere(const updraft::discover::Question& question,
                                     const updraft::discover::Answer::About& about, const std::string& codeHash) const
{
    const auto key = on() ? m_key.secret() : updraft::keys::KeyRing::Loaded();

    return key.ok() ? updraft::discover::Answer::make(question, about, key.key, codeHash) : std::string();
}

ServerApprover::Answer ServerApprover::changePolicy(const Json& body, const std::string& who, TimePoint now)
{
    return change(Paper::policy(), body, who, now);
}

ServerApprover::Answer ServerApprover::changeCatalog(const Json& body, const std::string& who, TimePoint now)
{
    return change(Paper::catalog(), body, who, now);
}

std::string ServerApprover::baseProblem(const Paper& paper, const PolicyFile& there, const Json& body,
                                        const updraft::Trust& trust, TimePoint now)
{
    const std::string name = paper.name;

    if (body["base"].asString() != (there.json.empty() ? std::string() : Crypto::sha256Hex(there.json)))
    {
        return "Someone changed the " + name + ". Review it again.";
    }

    // What somebody changed without a signature that counts is never approved over, unless a person looked through it
    // and says so.
    const bool resign = body["changes"].size() == 1 && body["changes"][0]["do"].asString() == "resign";

    if (there.json.empty())
    {
        return resign ? "There is no " + name + " to approve." : std::string();
    }

    if (resign)
    {
        return {};
    }

    const std::string why = trust.vouched(paper.kind, paper.right, there.json, there.signature, now);

    return why.empty()
               ? std::string()
               : "No machine accepts the current " + name + " (" + why + "). Review it and approve it again first.";
}

ServerApprover::Answer ServerApprover::change(const Paper& paper, const Json& body, const std::string& who,
                                              TimePoint now)
{
    if (!on())
    {
        return
        {
            409, Json().set("message", "This server approves nothing. Approve with your own key.").set("ok", false)
        };
    }

    if (!m_limits.take("person " + who, kPerPerson) || !m_limits.take("all", kForAll))
    {
        return refuse(429, "Too many changes in a short time. Wait a minute.", now);
    }

    if (!body["changes"].isArray() || !body["base"].isString())
    {
        return refuse(400, "expected {\"base\", \"changes\"}", now);
    }

    const updraft::Trust& trust = m_trust.now();
    const auto active = m_key.active();
    const auto key = m_key.secret();

    if (!key.ok())
    {
        return refuse(500, key.error, now);
    }

    std::string why = trust.approvalProblem(paper.right, active->publicKey, now);

    if (!why.empty())
    {
        return refuse(409, "This server may not approve that: " + why + ".", now);
    }

    const auto there = paper.current(folder());

    if (!there)
    {
        return refuse(500, there.error().message, now);
    }

    if (why = baseProblem(paper, *there, body, trust, now); !why.empty())
    {
        return refuse(409, why, now);
    }

    int status = 400;
    const auto made = paper.make(there->json, body["changes"], key.key, trust, now, &why, &status);

    if (!made)
    {
        return refuse(status, why, now);
    }

    if (why = paper.publish(folder(), { made->json, made->signature }, trust).why; !why.empty())
    {
        return refuse(500, why, now);
    }

    m_audit.changed(paper.recordedAs, m_key.account()->id,
                    Json()
                        .set("serial", made->serial)
                        .set("changes", updraft::fleet::AuditEntry::clean(made->changes, kMaxRecorded)),
                    now);
    return { 200, made->told() };
}
