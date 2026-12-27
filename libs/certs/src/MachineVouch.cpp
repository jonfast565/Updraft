#include "updraft/certs/MachineVouch.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/EnrolCode.h"
#include "updraft/model/MachineName.h"

#include <algorithm>

namespace updraft::certs
{

using base::Crypto;
using base::Json;
using base::Time;

std::string MachineVouch::make(const std::string& machine, std::string_view key, const std::string& name,
                               const Certificate& mine, std::string_view secretKey, base::TimePoint now)
{
    if (secretKey.size() != Crypto::kSecretKeyBytes ||
        secretKey.substr(Crypto::kSecretKeyBytes - Crypto::kPublicKeyBytes) != mine.key() ||
        name != MachineName::plain(name))
    {
        return {};
    }

    const std::string statement = Json()
                                      .set("machine", machine)
                                      .set("key", Crypto::toBase64(key))
                                      .set("name", name)
                                      .set("made", Time::toIso(now))
                                      .dump();
    const auto s = Signature::make(DocumentKind::Vouch, statement, secretKey);

    if (!s)
    {
        return {};
    }

    Signatures list;
    list.list.push_back(*s);
    return Json()
        .set("format", 1)
        .set("statement", Crypto::toBase64(statement))
        .set("certificate", Crypto::toBase64(mine.der()))
        .set("signatures", list.toJson())
        .dump();
}

std::optional<MachineVouch> MachineVouch::parse(std::string_view text, std::string* why)
{
    const auto fail = [why](const std::string& reason)
    {
        if (why)
        {
            *why = reason;
        }

        return std::nullopt;
    };

    const auto o = text.size() <= kMaxBytes ? Json::parse(text) : std::nullopt;

    if (!o || !o->isObject() || o->size() != 4 || (*o)["format"].integer() != 1)
    {
        return fail("that vouches for no machine");
    }

    const auto statement = Crypto::fromBase64Up((*o)["statement"].asString(), kMaxBytes);
    const auto der = Crypto::fromBase64Up((*o)["certificate"].asString(), Certificate::kMaxDer);
    const auto signatures = Signatures::read((*o)["signatures"], why);
    const auto certificate = der ? Certificate::parse(*der, why) : std::nullopt;

    if (!statement || !certificate || !signatures || signatures->list.size() != 1)
    {
        return fail("that vouches for no machine");
    }

    if (!signatures->list[0].verify(DocumentKind::Vouch, *statement, certificate->key()))
    {
        return fail("its signature is wrong");
    }

    const auto inner = Json::parse(*statement);

    if (!inner || !inner->isObject() || inner->size() != 4 || !(*inner)["name"].isString())
    {
        return fail("that vouches for no machine");
    }

    const auto key = Crypto::fromBase64((*inner)["key"].asString(), Crypto::kPublicKeyBytes);
    const auto made = Time::parseIso((*inner)["made"].asString());

    if (!key || !made || !MachineKey::validId((*inner)["machine"].asString()) ||
        MachineName::plain((*inner)["name"].asString()) != (*inner)["name"].asString())
    {
        return fail("that vouches for no machine");
    }

    MachineVouch v(*certificate);
    v.m_statement = *statement;
    v.m_machine = (*inner)["machine"].asString();
    v.m_key = *key;
    v.m_name = (*inner)["name"].asString();
    v.m_made = *made;
    return v;
}

std::string MachineVouch::problem(const Trust& trust, const std::vector<Certificate>& roots) const
{
    if (roots.empty())
    {
        return "this computer has no root certificate yet";
    }

    const bool issued = std::any_of(roots.begin(), roots.end(),
                                    [this](const Certificate& r)
                                    {
                                        return r.kind() == Certificate::Kind::Root && m_certificate.issuedBy(r);
                                    });
    if (!issued || m_certificate.kind() != Certificate::Kind::Person)
    {
        return "whoever vouched is nobody of this fleet";
    }

    if (m_made < m_certificate.from() || m_made >= m_certificate.until())
    {
        return "it was vouched for with a certificate that had ended";
    }

    if (!trust.file())
    {
        return "this computer has no trust file yet";
    }

    const auto& accounts = trust.file()->accounts;
    const auto a = std::find_if(accounts.begin(), accounts.end(),
                                [this](const Account& one)
                                {
                                    return one.id == by();
                                });

    if (a == accounts.end() || a->kind != Account::Kind::Person)
    {
        return by() + " is not in the fleet any more";
    }

    return a->allows(Right::kEnrol) ? "" : by() + " may not vouch for machines any more";
}

std::optional<EnrolledMachine> EnrolledMachine::read(const Json& entry, const Trust& trust,
                                                     const std::vector<Certificate>& roots,
                                                     const std::vector<std::string>& mine)
{
    EnrolledMachine m;
    m.machine = entry["machine"].asString();
    m.access = entry["access"].asString();
    m.enrolled = entry["enrolled"].asString();
    m.asked = entry["asked"].asString();
    const auto key = Crypto::fromBase64(entry["key"].asString(), Crypto::kPublicKeyBytes);

    if (!key || !MachineKey::validId(m.machine) || entry["chain"].size() > MachineKey::kMaxChain)
    {
        return std::nullopt;
    }

    m.key = *key;
    std::vector<MachineKey> chain;

    for (const Json& one : entry["chain"].array())
    {
        if (auto k = MachineKey::parse(one.asString(), nullptr))
        {
            chain.push_back(std::move(*k));
        }
    }

    if (const auto vouch = MachineVouch::parse(entry["vouch"].asString(), nullptr);
        vouch && vouch->machine() == m.machine)
    {
        m.note = vouch->problem(trust, roots);

        if (m.note.empty())
        {
            m.by = vouch->by();
            m.name = vouch->name();
            const Account* who = trust.file() ? trust.file()->find(m.by) : nullptr;
            m.byName = who && !who->label.empty() ? who->label : m.by;
            m.keys = MachineKey::since(vouch->key(), m.machine, chain);
            m.standing = m.keys.back() == m.key ? Standing::Vouched : Standing::Broken;

            if (m.standing == Standing::Broken)
            {
                m.keys.clear();
            }

            return m;
        }
    }

    // The check value was made over the first key, which is where the chain begins.
    const std::string &code = entry["code"].asString(), &check = entry["check"].asString();
    const bool whole = !chain.empty() && chain.front().machine() == m.machine &&
                       MachineKey::latest(chain.front().key(), m.machine, chain) == m.key;
    if (whole && std::any_of(mine.begin(), mine.end(),
                             [&](const std::string& k)
                             {
                                 const std::string secret = EnrolCode::secretFor(code, k);
                                 return !secret.empty() &&
                                        EnrolCode::checks(check, secret, m.machine, chain.front().key());
                             }))
    {
        m.standing = Standing::Fits;
        m.keys = MachineKey::since(chain.front().key(), m.machine, chain);
    }

    return m;
}

} // namespace updraft::certs
