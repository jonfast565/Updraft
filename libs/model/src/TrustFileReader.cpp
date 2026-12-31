#include "TrustFileReader.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Json.h"
#include "updraft/model/Account.h"
#include "updraft/model/AccountCertificate.h"
#include "updraft/model/ApproverLabel.h"
#include "updraft/model/KeyFingerprint.h"
#include "updraft/model/Right.h"
#include "updraft/model/TrustFile.h"

#include <algorithm>
#include <set>

namespace updraft
{

bool TrustFileReader::file(const base::Json& o, TrustFile* f)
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

    for (const base::Json& a : o["accounts"].array())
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

bool TrustFileReader::only(const base::Json& o, const std::string& what, std::initializer_list<std::string_view> names)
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

bool TrustFileReader::time(const base::Json& v, const std::string& what, base::TimePoint* out)
{
    const auto iso = v.isString() ? base::Time::parseOwn(v.asString()) : std::nullopt;

    if (!iso)
    {
        return no(what + " is not a time like 2026-12-23T12:00:00Z");
    }

    *out = *iso;

    return true;
}

bool TrustFileReader::words(const base::Json& o, const std::string& name, std::size_t max,
                            bool (*valid)(std::string_view), std::vector<std::string>* out)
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
    for (const base::Json& v : o[name].array())
    {
        if (!v.isString() || !valid(v.asString()) || !seen.insert(v.asString()).second)
        {
            return no(name + " is not valid");
        }

        out->push_back(v.asString());
    }

    return true;
}

bool TrustFileReader::kept(const base::Json& o, TrustFile* f)
{
    if (!o.contains("kept"))
    {
        return true;
    }

    return only(o["kept"], "kept", { "release", "grant" }) &&
           words(o["kept"], "release", TrustFile::kMaxKept, KeyFingerprint::valid, &f->keptReleases) &&
           words(o["kept"], "grant", TrustFile::kMaxKept, KeyFingerprint::valid, &f->keptGrants);
}

bool TrustFileReader::account(const base::Json& o, Account* a)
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

    // Trust files up to 0.40 spell it so, and only the root can write a new one.
    std::replace(a->may.begin(), a->may.end(), std::string("enrol"), std::string(Right::kEnroll));

    return scope(o["machines"], a) && certificates(o["certificates"], a);
}

bool TrustFileReader::scope(const base::Json& v, Account* a)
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

    for (const base::Json& m : v.array())
    {
        if (!m.isString() || !isHex(m.asString()))
        {
            return no(a->id + ": machines must be \"all\" or a list of machine ids");
        }

        a->machines.push_back(m.asString());
    }

    return true;
}

bool TrustFileReader::certificates(const base::Json& v, Account* a)
{
    if (!v.isArray() || v.size() == 0 || v.size() > Account::kMaxCertificates)
    {
        return no(a->id + " must have one certificate, or two while it is renewed");
    }

    for (const base::Json& c : v.array())
    {
        if (!only(c, a->id + ": a certificate", { "key", "from", "until", "x509" }))
        {
            return false;
        }

        const auto key = c["key"].isString()
                             ? base::Crypto::fromBase64(c["key"].asString(), base::Crypto::kPublicKeyBytes)
                             : std::nullopt;
        const auto der = c["x509"].isString() ? base::Crypto::fromBase64Up(c["x509"].asString(), 4096) : std::nullopt;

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

} // namespace updraft
