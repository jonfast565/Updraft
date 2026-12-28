#include "updraft/model/TrustFile.h"

#include "TrustFileReader.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/model/Account.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/Right.h"

#include <algorithm>
#include <set>

namespace updraft
{

using base::Crypto;
using base::Json;
using base::Time;

std::string TrustFile::rightsProblem(const Account& a)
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

    const auto matches = [](const AccountCertificate& c)
    {
        return c.until - c.from > Account::kLongestAutomation;
    };

    const bool tooLong = std::any_of(a.certificates.begin(), a.certificates.end(), matches);

    return tooLong ? "a certificate of automation lasts at most 30 days" : Right::automationProblem(a.may);
}

bool TrustFile::addKeys(const Account& account, std::set<std::string>* keys)
{
    for (const AccountCertificate& certificate : account.certificates)
    {
        if (!keys->insert(certificate.key).second)
        {
            return false;
        }
    }

    return true;
}

// What can only be said about all accounts together.
std::string TrustFile::together(const TrustFile& f)
{
    std::set<std::string> ids;
    std::set<std::string> labels;
    std::set<std::string> keys;
    std::set<std::string> automated;

    for (const Account& a : f.accounts)
    {
        if (!ids.insert(a.id).second)
        {
            return a.id + " is listed twice";
        }

        if (TrustFileReader::has(f.revoked, a.id))
        {
            return a.id + " was revoked: its id can't be used again";
        }

        if (!labels.insert(ApproverLabel::folded(a.name())).second)
        {
            return a.id + ": its name looks the same as another account's";
        }

        if (!addKeys(a, &keys))
        {
            return a.id + ": a key is listed twice";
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

Json TrustFile::strings(const std::vector<std::string>& list)
{
    Json out = Json::Array{};

    for (const std::string& s : list)
    {
        out.push(s);
    }

    return out;
}

Json TrustFile::accountJson(const Account& a)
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

    Json json = Json()
                    .set("id", a.id)
                    .set("kind", Account::kindName(a.kind))
                    .set("may", strings(a.may))
                    .set("certificates", std::move(certificates));

    json.set("machines", a.allMachines ? Json("all") : strings(a.machines));
    return a.label.empty() ? json : json.set("label", a.label);
}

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
    const auto parsed = Json::parse(text, &bad);

    if (!parsed)
    {
        return fail(bad);
    }

    TrustFile file;

    TrustFileReader reader;
    if (!reader.file(*parsed, &file))
    {
        return fail(reader.bad);
    }

    if (bad = together(file); !bad.empty())
    {
        return fail(bad);
    }

    return file;
}

std::string TrustFile::dump() const
{
    Json all = Json::Array{};

    for (const Account& a : accounts)
    {
        all.push(accountJson(a));
    }

    Json json = Json()
                    .set("format", 1)
                    .set("serial", serial)
                    .set("issued", Time::toIso(issued))
                    .set("accounts", std::move(all));

    if (!twoPersonActions.empty())
    {
        json.set("require_cosign", strings(twoPersonActions));
    }

    if (!revoked.empty())
    {
        json.set("revoked", strings(revoked));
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
        json.set("kept", std::move(kept));
    }

    return json.dump(1) + "\n";
}

std::string TrustFile::problem() const
{
    std::string why;

    return parse(dump(), &why) ? std::string() : why;
}

void TrustFile::warnOfTwo(const std::string& action, std::vector<std::string>* out) const
{
    const auto isPersonWhoMay = [&](const Account& account)
    {
        return account.kind == Account::Kind::Person && account.allows(Right::forCommand(action));
    };

    const auto able = std::count_if(accounts.begin(), accounts.end(), isPersonWhoMay);
    if (able < 2)
    {
        out->push_back(action + " needs two people, and " + std::to_string(able) + " may approve it");
    }

    for (const Account& account : accounts)
    {
        if (account.kind == Account::Kind::Automation && account.allows(Right::forCommand(action)))
        {
            out->push_back(action + " needs two people, so " + account.name() + " can't approve it");
        }
    }
}

std::vector<std::string> TrustFile::warnings(base::TimePoint now) const
{
    std::vector<std::string> out;

    for (const std::string& action : twoPersonActions)
    {
        warnOfTwo(action, &out);
    }

    const auto isStillGood = [now](const AccountCertificate& certificate)
    {
        return now < certificate.until;
    };

    for (const Account& account : accounts)
    {
        if (std::none_of(account.certificates.begin(), account.certificates.end(), isStillGood))
        {
            out.push_back(account.name() + "'s certificate has ended");
        }
    }

    return out;
}

std::string TrustFile::beside(const std::string& policyPath)
{
    const std::size_t slash = policyPath.rfind('/');

    return (slash == std::string::npos ? std::string() : policyPath.substr(0, slash + 1)) + kName;
}

const Account* TrustFile::find(std::string_view id) const
{
    const auto hasId = [&](const Account& a)
    {
        return a.id == id;
    };

    const auto it = std::find_if(accounts.begin(), accounts.end(), hasId);

    return it == accounts.end() ? nullptr : &*it;
}

const Account* TrustFile::holder(std::string_view fingerprint) const
{
    const auto isIt = [&](const AccountCertificate& certificate)
    {
        return certificate.fingerprint() == fingerprint;
    };

    for (const Account& account : accounts)
    {
        if (std::any_of(account.certificates.begin(), account.certificates.end(), isIt))
        {
            return &account;
        }
    }

    return nullptr;
}

bool TrustFile::needsTwo(std::string_view action) const
{
    return TrustFileReader::has(twoPersonActions, action);
}

bool TrustFile::keepsRelease(std::string_view sha256) const
{
    return TrustFileReader::has(keptReleases, sha256);
}

bool TrustFile::keepsGrant(std::string_view sha256) const
{
    return TrustFileReader::has(keptGrants, sha256);
}

} // namespace updraft
