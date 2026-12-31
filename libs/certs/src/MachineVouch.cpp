#include "updraft/certs/MachineVouch.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/EnrollCode.h"
#include "updraft/model/MachineKey.h"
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
    const auto signature = Signature::make(DocumentKind::Vouch, statement, secretKey);

    if (!signature)
    {
        return {};
    }

    Signatures list;

    list.list.push_back(*signature);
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

    MachineVouch vouch(*certificate);
    vouch.m_statement = *statement;
    vouch.m_machine = (*inner)["machine"].asString();
    vouch.m_key = *key;
    vouch.m_name = (*inner)["name"].asString();
    vouch.m_made = *made;

    return vouch;
}

std::string MachineVouch::problem(const Trust& trust, const std::vector<Certificate>& roots) const
{
    if (roots.empty())
    {
        return "this computer has no root certificate yet";
    }

    const auto matches = [this](const Certificate& r)
    {
        return r.kind() == Certificate::Kind::Root && m_certificate.issuedBy(r);
    };

    const bool issued = std::ranges::any_of(roots, matches);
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

    const auto hasId = [this](const Account& one)
    {
        return one.id == by();
    };

    const auto found = std::ranges::find_if(accounts, hasId);

    if (found == accounts.end() || found->kind != Account::Kind::Person)
    {
        return by() + " is not in the fleet any more";
    }

    return found->allows(Right::kEnroll) ? "" : by() + " may not vouch for machines any more";
}

} // namespace updraft::certs
