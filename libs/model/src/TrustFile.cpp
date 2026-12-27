#include "updraft/model/TrustFile.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Signatures.h"

#include <algorithm>
#include <set>

namespace updraft
{

using base::Crypto;
using base::Json;
using base::Time;

namespace
{

template <class List>
bool has(const List& list, std::string_view item)
{
    return std::find(std::begin(list), std::end(list), item) != std::end(list);
}

bool isLower(char c)
{
    return c >= 'a' && c <= 'z';
}

bool isDigit(char c)
{
    return c >= '0' && c <= '9';
}

bool isHex(std::string_view s)
{
    return !s.empty() && s.size() <= 64 &&
           std::all_of(s.begin(), s.end(),
                       [](char c)
                       {
                           return isDigit(c) || (c >= 'a' && c <= 'f');
                       });
}

bool isWord(std::string_view s)
{
    return !s.empty() && isLower(s[0]) &&
           std::all_of(s.begin(), s.end(),
                       [](char c)
                       {
                           return isLower(c) || isDigit(c) || c == '-';
                       });
}

// The rights one kind of service holds; nothing else goes together with them.
const std::vector<std::vector<std::string_view>> kServices
{
    { Right::kPolicy, Right::kSoftware, Right::kSettings },
    { Right::kRelease },
    { Right::kActivation }
};
// The commands automation may sign. fleet::Rights has the same list, and a test compares them: nothing here that shows or steers a screen, changes
// accounts, or makes and boots computers.
constexpr std::string_view kAutomatic[] =
{
    "command:check-now", "command:install", "command:rollback", "command:restart", "command:run-script",
    "command:packages", "command:job"
};
constexpr std::string_view kPeopleOnly[] =
{
    Right::kGrant, Right::kEnrol, Right::kProtectedSettings, Right::kUnlimitedTime
};

// Reads one JSON document; the first thing that is wrong stops it and is what the caller hears.
class Reader
{
public:
    std::string bad;

    bool file(const Json& o, TrustFile* f)
    {
        if (!only(o, "it", { "format", "serial", "issued", "accounts", "require_cosign", "revoked", "kept" }))
        {
            return false;
        }

        if (o["format"].integer() != 1)
        {
            return no("it is of a kind this version does not know");
        }

        const auto serial = o["serial"].integer();

        if (!serial || *serial < 1 || *serial > (std::int64_t(1) << 53))
        {
            return no("serial is not valid");
        }

        f->serial = *serial;

        if (!time(o["issued"], "issued", &f->issued) || !o["accounts"].isArray() ||
            o["accounts"].size() > TrustFile::kMaxAccounts)
        {
            return no("accounts is not valid");
        }

        for (const Json& a : o["accounts"].array())
        {
            if (Account one; account(a, &one))
            {
                f->accounts.push_back(std::move(one));
            }
            else
            {
                return false;
            }
        }

        return words(o, "require_cosign", 64, isWord, &f->twoPersonActions) &&
               words(o, "revoked", TrustFile::kMaxRevoked, Account::validId, &f->revoked) && kept(o, f);
    }

private:
    bool no(std::string text)
    {
        if (bad.empty())
        {
            bad = std::move(text);
        }

        return false;
    }

    bool only(const Json& o, const std::string& what, std::initializer_list<std::string_view> names)
    {
        if (!o.isObject())
        {
            return no(what + " is not an object");
        }

        for (const auto& [name, value] : o.object())
        {
            if (!has(names, name))
            {
                return no(what + " has an unknown member '" + ApproverLabel::revealed(name.substr(0, 40)) + "'");
            }
        }

        return true;
    }

    bool time(const Json& v, const std::string& what, base::TimePoint* out)
    {
        const auto t = v.isString() ? Time::parseIso(v.asString()) : std::nullopt;

        if (!t || Time::toIso(*t) != v.asString())
        {
            return no(what + " is not a time like 2026-12-23T12:00:00Z");
        }

        *out = *t;
        return true;
    }

    // An optional list of different words.
    bool words(const Json& o, const std::string& name, std::size_t max, bool (*valid)(std::string_view),
               std::vector<std::string>* out)
    {
        if (!o.contains(name))
        {
            return true;
        }

        if (!o[name].isArray() || o[name].size() > max)
        {
            return no(name + " is not valid");
        }

        std::set<std::string> seen;
        for (const Json& v : o[name].array())
        {
            if (!v.isString() || !valid(v.asString()) || !seen.insert(v.asString()).second)
            {
                return no(name + " is not valid");
            }

            out->push_back(v.asString());
        }

        return true;
    }

    bool kept(const Json& o, TrustFile* f)
    {
        if (!o.contains("kept"))
        {
            return true;
        }

        return only(o["kept"], "kept", { "release", "grant" }) &&
               words(o["kept"], "release", TrustFile::kMaxKept, KeyFingerprint::valid, &f->keptReleases) &&
               words(o["kept"], "grant", TrustFile::kMaxKept, KeyFingerprint::valid, &f->keptGrants);
    }

    bool account(const Json& o, Account* a)
    {
        if (!only(o, "an account", { "id", "kind", "label", "certificates", "may", "machines" }))
        {
            return false;
        }

        a->id = o["id"].asString();

        if (!Account::validId(a->id))
        {
            return no("an account's id is not valid");
        }

        const std::string kind = o["kind"].asString();
        const auto known = Account::kindFrom(kind);

        if (!known)
        {
            return no(a->id + ": kind must be service, person or automation");
        }

        a->kind = *known;
        a->label = o["label"].asString();

        if (o.contains("label") && !ApproverLabel::valid(a->label))
        {
            return no(
                a->id +
                ": label must be one line of 1 to 60 characters, with no control, invisible or text-direction characters");
        }

        if (!o.contains("may") || !words(o, "may", Account::kMaxRights, Right::wellFormed, &a->may))
        {
            return no(a->id + ": may is not valid");
        }

        return scope(o["machines"], a) && certificates(o["certificates"], a);
    }

    bool scope(const Json& v, Account* a)
    {
        a->allMachines = v.isString() && v.asString() == "all";

        if (a->allMachines)
        {
            return true;
        }

        if (!v.isArray() || v.size() == 0 || v.size() > Account::kMaxMachines)
        {
            return no(a->id + ": machines must be \"all\" or a list of machine ids");
        }

        for (const Json& m : v.array())
        {
            if (!m.isString() || !isHex(m.asString()))
            {
                return no(a->id + ": machines must be \"all\" or a list of machine ids");
            }

            a->machines.push_back(m.asString());
        }

        return true;
    }

    bool certificates(const Json& v, Account* a)
    {
        if (!v.isArray() || v.size() == 0 || v.size() > Account::kMaxCertificates)
        {
            return no(a->id + " must have one certificate, or two while it is renewed");
        }

        for (const Json& c : v.array())
        {
            if (!only(c, a->id + ": a certificate", { "key", "from", "until", "x509" }))
            {
                return false;
            }

            const auto key =
                c["key"].isString() ? Crypto::fromBase64(c["key"].asString(), Crypto::kPublicKeyBytes) : std::nullopt;
            const auto der = c["x509"].isString() ? Crypto::fromBase64Up(c["x509"].asString(), 4096) : std::nullopt;

            if (!key || !der || der->empty())
            {
                return no(a->id + ": a certificate is not valid");
            }

            AccountCertificate out
            {
                *key,
                {},
                {},
                *der
            };

            if (!time(c["from"], a->id + ": from", &out.from) || !time(c["until"], a->id + ": until", &out.until))
            {
                return false;
            }

            if (out.from >= out.until)
            {
                return no(a->id + ": a certificate ends before it starts");
            }

            a->certificates.push_back(std::move(out));
        }

        return true;
    }
};

std::string rightsProblem(const Account& a)
{
    switch (a.kind)
    {
    case Account::Kind::Service:
        return Right::serviceProblem(a.may);
    case Account::Kind::Person:
        return Right::personProblem(a.may);
    case Account::Kind::Automation:
        break;
    }

    if (a.allMachines)
    {
        return "automation is for named machines, never for all";
    }

    const bool tooLong = std::any_of(a.certificates.begin(), a.certificates.end(),
                                     [](const AccountCertificate& c)
                                     {
                                         return c.until - c.from > Account::kLongestAutomation;
                                     });
    return tooLong ? "a certificate of automation lasts at most 30 days" : Right::automationProblem(a.may);
}

// What can only be said about all accounts together.
std::string together(const TrustFile& f)
{
    std::set<std::string> ids, labels, keys, automated;

    for (const Account& a : f.accounts)
    {
        if (!ids.insert(a.id).second)
        {
            return a.id + " is listed twice";
        }

        if (has(f.revoked, a.id))
        {
            return a.id + " was revoked: its id can't be used again";
        }

        if (!labels.insert(ApproverLabel::folded(a.name())).second)
        {
            return a.id + ": its name looks the same as another account's";
        }

        for (const AccountCertificate& c : a.certificates)
        {
            if (!keys.insert(c.key).second)
            {
                return a.id + ": a key is listed twice";
            }
        }

        const std::string rights = rightsProblem(a);
        if (!rights.empty())
        {
            return a.id + ": " + rights;
        }

        if (a.kind == Account::Kind::Automation)
        {
            automated.insert(a.machines.begin(), a.machines.end());
        }
    }

    if (automated.size() > Account::kMaxAutomated)
    {
        return "automation may reach at most " + std::to_string(Account::kMaxAutomated) +
               " machines, over all its accounts together";
    }

    return {};
}

Json strings(const std::vector<std::string>& list)
{
    Json out = Json::Array{};

    for (const std::string& s : list)
    {
        out.push(s);
    }

    return out;
}

Json accountJson(const Account& a)
{
    Json certificates = Json::Array{};

    for (const AccountCertificate& c : a.certificates)
    {
        certificates.push(Json()
                              .set("key", Crypto::toBase64(c.key))
                              .set("from", Time::toIso(c.from))
                              .set("until", Time::toIso(c.until))
                              .set("x509", Crypto::toBase64(c.x509)));
    }

    Json o = Json()
                 .set("id", a.id)
                 .set("kind", Account::kindName(a.kind))
                 .set("may", strings(a.may))
                 .set("certificates", std::move(certificates));
    o.set("machines", a.allMachines ? Json("all") : strings(a.machines));
    return a.label.empty() ? o : o.set("label", a.label);
}

} // namespace

// ---- rights ------------------------------------------------------------------------------------------------------------

bool Right::wellFormed(std::string_view r)
{
    const std::size_t colon = r.find(':');

    if (r.size() > 64)
    {
        return false;
    }

    return colon == std::string_view::npos ? isWord(r) : isWord(r.substr(0, colon)) && isWord(r.substr(colon + 1));
}

bool Right::known(std::string_view r)
{
    return has(kPeopleOnly, r) || std::any_of(kServices.begin(), kServices.end(),
                                              [&](const auto& g)
                                              {
                                                  return has(g, r);
                                              });
}

std::string Right::serviceProblem(const std::vector<std::string>& rights)
{
    const std::vector<std::string_view>* mine = nullptr;
    for (const std::string& r : rights)
    {
        if (r.rfind("command:", 0) == 0 || has(kPeopleOnly, r))
        {
            return "a service can't hold " + r;
        }

        const auto group = std::find_if(kServices.begin(), kServices.end(),
                                        [&](const auto& g)
                                        {
                                            return has(g, r);
                                        });

        if (group == kServices.end())
        {
            continue;
        }

        if (mine && mine != &*group)
        {
            return "one service can't hold " + r + " and " + rights.front();
        }

        mine = &*group;
    }

    return {};
}

std::string Right::personProblem(const std::vector<std::string>& rights)
{
    return has(rights, kActivation) ? std::string("a person can't hold ") + kActivation : std::string();
}

bool Right::automatic(std::string_view right)
{
    return has(kAutomatic, right);
}

std::string Right::automationProblem(const std::vector<std::string>& rights)
{
    const auto it = std::find_if_not(rights.begin(), rights.end(),
                                     [](const std::string& r)
                                     {
                                         return automatic(r);
                                     });
    return it == rights.end() ? std::string() : "automation can't hold " + *it;
}

// ---- accounts ----------------------------------------------------------------------------------------------------------

std::string AccountCertificate::fingerprint() const
{
    return KeyFingerprint::of(key);
}

std::string Account::kindName(Kind k)
{
    switch (k)
    {
    case Kind::Service:
        return "service";
    case Kind::Person:
        return "person";
    case Kind::Automation:
        break;
    }

    return "automation";
}

std::optional<Account::Kind> Account::kindFrom(std::string_view name)
{
    for (const Kind k : { Kind::Service, Kind::Person, Kind::Automation })
    {
        if (kindName(k) == name)
        {
            return k;
        }
    }

    return std::nullopt;
}

bool Account::validId(std::string_view id)
{
    if (id.empty() || id.size() > kMaxId || !(isLower(id[0]) || isDigit(id[0])))
    {
        return false;
    }

    return std::all_of(id.begin(), id.end(),
                       [](char c)
                       {
                           return isLower(c) || isDigit(c) || c == '-' || c == '_' || c == '.';
                       });
}

bool Account::allows(std::string_view right) const
{
    return has(may, right);
}

bool Account::covers(std::string_view machineId) const
{
    return allMachines || has(machines, machineId);
}

// ---- the file ----------------------------------------------------------------------------------------------------------

std::optional<TrustFile> TrustFile::parse(std::string_view text, std::string* why)
{
    const auto fail = [why](std::string t)
    {
        if (why)
        {
            *why = std::move(t);
        }

        return std::nullopt;
    };

    if (text.size() > kMaxBytes)
    {
        return fail("it is too big");
    }

    std::string bad;
    const auto o = Json::parse(text, &bad);

    if (!o)
    {
        return fail(bad);
    }

    TrustFile f;

    Reader r;
    if (!r.file(*o, &f))
    {
        return fail(r.bad);
    }

    if (bad = together(f); !bad.empty())
    {
        return fail(bad);
    }

    return f;
}

std::string TrustFile::dump() const
{
    Json all = Json::Array{};

    for (const Account& a : accounts)
    {
        all.push(accountJson(a));
    }

    Json o = Json()
                 .set("format", 1)
                 .set("serial", serial)
                 .set("issued", Time::toIso(issued))
                 .set("accounts", std::move(all));

    if (!twoPersonActions.empty())
    {
        o.set("require_cosign", strings(twoPersonActions));
    }

    if (!revoked.empty())
    {
        o.set("revoked", strings(revoked));
    }

    Json kept = Json::Object{};

    if (!keptReleases.empty())
    {
        kept.set("release", strings(keptReleases));
    }

    if (!keptGrants.empty())
    {
        kept.set("grant", strings(keptGrants));
    }

    if (kept.size() > 0)
    {
        o.set("kept", std::move(kept));
    }

    return o.dump(1) + "\n";
}

std::string TrustFile::problem() const
{
    std::string why;
    return parse(dump(), &why) ? std::string() : why;
}

std::vector<std::string> TrustFile::warnings(base::TimePoint now) const
{
    std::vector<std::string> out;

    for (const std::string& action : twoPersonActions)
    {
        const auto able =
            std::count_if(accounts.begin(), accounts.end(),
                          [&](const Account& a)
                          {
                              return a.kind == Account::Kind::Person && a.allows(Right::forCommand(action));
                          });
        if (able < 2)
        {
            out.push_back(action + " needs two people, and " + std::to_string(able) + " may approve it");
        }

        for (const Account& a : accounts)
        {
            if (a.kind == Account::Kind::Automation && a.allows(Right::forCommand(action)))
            {
                out.push_back(action + " needs two people, so " + a.name() + " can't approve it");
            }
        }
    }

    for (const Account& a : accounts)
    {
        if (std::none_of(a.certificates.begin(), a.certificates.end(),
                         [now](const AccountCertificate& c)
                         {
                             return now < c.until;
                         }))
        {
            out.push_back(a.name() + "'s certificate has ended");
        }
    }

    return out;
}

bool Account::runsCode() const
{
    return std::any_of(may.begin(), may.end(),
                       [](const std::string& r)
                       {
                           return r.starts_with("command:");
                       });
}

bool Account::isShort() const
{
    return runsCode() && !certificates.empty() &&
           certificates.back().until - certificates.back().from <= kShort + std::chrono::hours(24);
}

base::TimePoint Account::until() const
{
    base::TimePoint last{};

    for (const AccountCertificate& c : certificates)
    {
        last = std::max(last, c.until);
    }

    return last;
}

std::string TrustFile::beside(const std::string& policyPath)
{
    const std::size_t slash = policyPath.rfind('/');
    return (slash == std::string::npos ? std::string() : policyPath.substr(0, slash + 1)) + kName;
}

const Account* TrustFile::find(std::string_view id) const
{
    const auto it = std::find_if(accounts.begin(), accounts.end(),
                                 [&](const Account& a)
                                 {
                                     return a.id == id;
                                 });
    return it == accounts.end() ? nullptr : &*it;
}

const Account* TrustFile::holder(std::string_view fingerprint) const
{
    for (const Account& a : accounts)
    {
        for (const AccountCertificate& c : a.certificates)
        {
            if (c.fingerprint() == fingerprint)
            {
                return &a;
            }
        }
    }

    return nullptr;
}

bool TrustFile::needsTwo(std::string_view action) const
{
    return has(twoPersonActions, action);
}

bool TrustFile::keepsRelease(std::string_view sha256) const
{
    return has(keptReleases, sha256);
}

bool TrustFile::keepsGrant(std::string_view sha256) const
{
    return has(keptGrants, sha256);
}

} // namespace updraft
