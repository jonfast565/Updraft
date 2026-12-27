#include "updraft/model/Trust.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/RootChain.h"

#include <algorithm>

namespace updraft
{

using base::Crypto;
using base::Json;

std::optional<TrustFile> Trust::read(std::string_view json, std::string_view sigFile, std::string* why) const
{
    const auto fail = [why](std::string text)
    {
        *why = std::move(text);
        return std::nullopt;
    };

    if (m_root.size() != Crypto::kPublicKeyBytes)
    {
        return fail("this machine has no root certificate");
    }

    if (json.size() > TrustFile::kMaxBytes)
    {
        return fail("trust.json is too big");
    }

    if (!Signatures::parse(sigFile, why))
    {
        return std::nullopt;
    }

    if (!rootSigned(json, sigFile))
    {
        return fail("trust.json is not approved by this machine's root");
    }

    std::string bad;
    auto f = TrustFile::parse(json, &bad);

    if (!f)
    {
        return fail("trust.json is not valid: " + bad);
    }

    if (f->holder(KeyFingerprint::of(m_root)))
    {
        return fail("trust.json is not valid: the root can't be an account");
    }

    for (const Account& a : f->accounts)
    {
        for (const AccountCertificate& c : a.certificates)
        {
            if (m_check && !(bad = m_check(a, c)).empty())
            {
                return fail("trust.json is not valid: " + a.id + "'s certificate: " + bad);
            }
        }
    }

    return f;
}

bool Trust::rootSigned(std::string_view json, std::string_view sigFile) const
{
    const auto signatures = Signatures::parse(sigFile, nullptr);
    return signatures && std::any_of(signatures->list.begin(), signatures->list.end(),
                                     [&](const Signature& s)
                                     {
                                         return s.verify(DocumentKind::Trust, json, m_root);
                                     });
}

std::string Trust::seenAs(std::string_view json, std::string_view sigFile, std::string_view roots)
{
    std::string all(json);

    for (const std::string_view more : { sigFile, roots })
    {
        (all += '\n') += more;
    }

    return Crypto::sha256Hex(all);
}

bool Trust::goTo(std::string_view certificate)
{
    const std::string key = rootKeyIn(certificate);
    const CertificateCheck check = m_under ? m_under(certificate) : m_check;

    if (key.empty() || (m_under && !check))
    {
        return false;
    }

    m_root = key;
    m_moved = key == m_home ? std::string_view() : certificate;
    m_check = check;
    return true;
}

// To the root that signed this trust file, when the chain leads there. One that leads anywhere else is no reason to move.
bool Trust::follow(std::string_view json, std::string_view sigFile, std::string_view roots, std::string* why)
{
    const auto chain = RootChain::parse(roots, why);

    if (!chain)
    {
        return false;
    }

    for (const RootChain::Step* s : chain->after(m_root))
    {
        Trust there = *this;

        if (!there.goTo(s->certificate))
        {
            *why = "roots.json names an invalid root";
            return false;
        }

        if (!there.rootSigned(json, sigFile))
        {
            continue;
        }

        *this = std::move(there);
        return true;
    }

    *why = "trust.json is not approved by this machine's root, nor by one that followed it";
    return false;
}

std::string Trust::rootKeyIn(std::string_view der)
{
    // SubjectPublicKeyInfo { AlgorithmIdentifier { 1.3.101.112 }, BIT STRING of 32 bytes }: always these twelve bytes, then the key
    static constexpr std::string_view kHead("\x30\x2A\x30\x05\x06\x03\x2B\x65\x70\x03\x21\x00", 12);
    const std::size_t at = der.find(kHead);

    if (at == std::string_view::npos || der.find(kHead, at + 1) != std::string_view::npos ||
        der.size() - at < kHead.size() + Crypto::kPublicKeyBytes)
    {
        return {};
    }

    return std::string(der.substr(at + kHead.size(), Crypto::kPublicKeyBytes));
}

std::string Trust::rootKeyInText(std::string_view pem)
{
    static constexpr std::string_view kBegin = "-----BEGIN CERTIFICATE-----", kEnd = "-----END CERTIFICATE-----";
    if (const std::size_t at = pem.find(kBegin); at != std::string_view::npos)
    {
        pem.remove_prefix(at + kBegin.size());
        const std::size_t end = pem.find(kEnd);

        if (end == std::string_view::npos)
        {
            return {};
        }

        pem = pem.substr(0, end);
    }

    std::string base64(pem);
    std::erase_if(base64,
                  [](char c)
                  {
                      return c == '\r' || c == '\n' || c == ' ' || c == '\t';
                  });
    return rootKeyIn(Crypto::fromBase64Up(base64, RootChain::kMaxCertificate).value_or(std::string()));
}

void Trust::restore(std::string_view saved)
{
    m_file.reset();
    m_json = m_sig = m_problem = m_moved = {};
    m_root = m_home;
    m_check = m_homeCheck;

    if (saved.empty())
    {
        return;
    }

    const auto o = Json::parse(saved);

    if (o && (*o)["format"].integer() == 1 && KeyFingerprint::valid((*o)["root"].asString()) &&
        (*o)["root"].asString() != KeyFingerprint::of(m_home))
    {
        return;
    }

    const bool moved = o && o->contains("moved_to");
    const auto to =
        moved ? Crypto::fromBase64Up((*o)["moved_to"].asString(), RootChain::kMaxCertificate) : std::nullopt;
    if (moved && (!to || !goTo(*to)))
    {
        m_problem = "the record of trusted accounts is damaged";
        return;
    }

    const auto json = o ? Crypto::fromBase64Up((*o)["trust"].asString(), TrustFile::kMaxBytes) : std::nullopt;
    std::string why;
    m_file = json ? read(*json, (*o)["signature"].asString(), &why) : std::nullopt;

    if (!m_file)
    {
        m_problem = "the record of trusted accounts is damaged";
        return;
    }

    m_json = *json;
    m_sig = (*o)["signature"].asString();
}

std::string Trust::toJson() const
{
    if (!m_file)
    {
        return {};
    }

    Json o = Json()
                 .set("format", 1)
                 .set("root", KeyFingerprint::of(m_home))
                 .set("trust", Crypto::toBase64(m_json))
                 .set("signature", m_sig);

    if (!m_moved.empty())
    {
        o.set("moved_to", Crypto::toBase64(m_moved));
    }

    return o.dump();
}

Trust::Taken Trust::take(std::string_view json, std::string_view sigFile, std::string* why, std::string_view roots)
{
    why->clear();
    const auto refuse = [why](std::string text)
    {
        *why = std::move(text);
        return Taken::Refused;
    };

    if (!m_problem.empty())
    {
        return refuse(m_problem);
    }

    if (m_file && json == m_json)
    {
        return Taken::Same;
    }

    if (!roots.empty() && !rootSigned(json, sigFile))
    {
        Trust there = *this;

        if (!there.follow(json, sigFile, roots, why))
        {
            return Taken::Refused;
        }

        const Taken taken = there.take(json, sigFile, why);

        if (taken == Taken::Changed)
        {
            *this = std::move(there);
        }

        return taken;
    }

    auto next = read(json, sigFile, why);

    if (!next)
    {
        return Taken::Refused;
    }

    if (m_file && next->serial < m_file->serial)
    {
        return Taken::Same; // an old one, still on some server: no reason to complain
    }

    if (m_file && next->serial == m_file->serial)
    {
        return refuse("trust.json changed without a new serial");
    }

    m_file = std::move(next);
    m_json = json;
    m_sig = sigFile;
    return Taken::Changed;
}

// Why no signature counts. A clock that is wrong is named as such: the certificates are then not to blame.
Trust::Verdict Trust::nobody(const std::vector<Signature>& signatures, bool bad, base::TimePoint now) const
{
    if (bad)
    {
        return { {}, "signature verification failed", "bad-signature" };
    }

    for (const Signature& s : signatures)
    {
        const Account* a = m_file->holder(s.key);

        if (!a)
        {
            continue;
        }

        const auto c = std::find_if(a->certificates.begin(), a->certificates.end(),
                                    [&](const AccountCertificate& x)
                                    {
                                        return x.fingerprint() == s.key;
                                    });

        if (now < m_file->issued || now < c->from)
        {
            return { {}, "this computer's clock is wrong: it says " + base::Time::toIso(now), "clock-wrong" };
        }

        return { {}, a->name() + "'s certificate ended " + base::Time::toIso(c->until), "certificate-ended" };
    }

    return { {}, "approved by a key this machine does not trust", "unknown-key" };
}

Trust::Verdict Trust::approversOf(DocumentKind kind, std::string_view document,
                                  const std::vector<Signature>& signatures, base::TimePoint now) const
{
    if (!m_problem.empty())
    {
        return { {}, m_problem, "no-trust-file" };
    }

    if (!m_file)
    {
        return { {}, "no trust file yet", "no-trust-file" };
    }

    Verdict v;
    bool bad = false;

    for (const Account& a : m_file->accounts)
    {
        bool mine = false;

        for (const AccountCertificate& c : a.certificates)
        {
            for (const Signature& s : signatures)
            {
                if (s.key != c.fingerprint() || !c.valid(now))
                {
                    continue;
                }

                if (s.verify(kind, document, c.key))
                {
                    mine = true; // two certificates of one account are one signer
                }
                else
                {
                    bad = true;
                }
            }
        }

        if (mine)
        {
            v.approvers.push_back(&a);
        }
    }

    return v.approvers.empty() ? nobody(signatures, bad, now) : v;
}

// What the root vouches for by its hash, now that the certificate it was signed with is gone.
bool Trust::keeps(DocumentKind kind, std::string_view document) const
{
    if (!m_problem.empty() || !m_file)
    {
        return false;
    }

    if (kind == DocumentKind::Release)
    {
        return m_file->keepsRelease(Crypto::sha256Hex(document));
    }

    return kind == DocumentKind::Grant && m_file->keepsGrant(Crypto::sha256Hex(document));
}

// Some documents are there to say that a person decided.
bool Trust::mayBe(DocumentKind kind, const Account& a)
{
    return kind != DocumentKind::StepBack || a.kind == Account::Kind::Person;
}

std::string Trust::verify(DocumentKind kind, std::string_view right, std::string_view document,
                          std::string_view sigFile, std::string_view machineId, base::TimePoint now,
                          std::string* signer) const
{
    if (keeps(kind, document))
    {
        return {};
    }

    std::string why;
    const auto signatures = Signatures::parse(sigFile, &why);

    if (!signatures)
    {
        return why;
    }

    const Verdict v = approversOf(kind, document, signatures->list, now);

    if (!v.ok())
    {
        return v.error;
    }

    const auto able = [&](const Account* a)
    {
        return a->allows(right) && a->covers(machineId) && mayBe(kind, *a);
    };

    const auto person = [&](const Account* a)
    {
        return able(a) && a->kind == Account::Kind::Person;
    };

    auto by =
        std::find_if(v.approvers.begin(), v.approvers.end(), person); // where both signed, it is the person's word

    if (by == v.approvers.end())
    {
        by = std::find_if(v.approvers.begin(), v.approvers.end(), able);
    }

    if (by != v.approvers.end())
    {
        if (signer)
        {
            *signer = (*by)->id;
        }

        return {};
    }

    const Account& a = *v.approvers.front();

    if (!mayBe(kind, a))
    {
        return a.name() + " may not approve this: only a person may";
    }

    return a.name() + (a.allows(right) ? " may not approve for this machine"
                                       : " may not approve this: it needs the right '" + std::string(right) + "'");
}

std::string Trust::vouched(DocumentKind kind, std::string_view right, std::string_view document,
                           std::string_view sigFile, base::TimePoint now) const
{
    if (keeps(kind, document))
    {
        return {};
    }

    std::string why;
    const auto signatures = Signatures::parse(sigFile, &why);

    if (!signatures)
    {
        return why;
    }

    const Verdict v = approversOf(kind, document, signatures->list, now);

    if (!v.ok())
    {
        return v.error;
    }

    const bool able = std::any_of(v.approvers.begin(), v.approvers.end(),
                                  [&](const Account* a)
                                  {
                                      return a->allows(right) && mayBe(kind, *a);
                                  });
    return able ? std::string()
           : !mayBe(kind, *v.approvers.front())
               ? v.approvers.front()->name() + " may not approve this: only a person may"
               : v.approvers.front()->name() + " may not approve this: it needs the right '" + std::string(right) + "'";
}

std::string Trust::serverProblem(std::string_view publicKey, std::string_view machineId, base::TimePoint now) const
{
    if (!m_file)
    {
        return "there is no trust file yet";
    }

    const std::string key = KeyFingerprint::of(publicKey);
    const Account* a = m_file->holder(key);

    static const std::vector<std::string> most = { Right::kPolicy, Right::kSettings, Right::kSoftware };
    const bool server = a && a->kind == Account::Kind::Service &&
                        std::all_of(a->may.begin(), a->may.end(),
                                    [](const std::string& r)
                                    {
                                        return std::find(most.begin(), most.end(), r) != most.end();
                                    });
    if (!server)
    {
        return "that server is not in the trust file";
    }

    if (!a->covers(machineId))
    {
        return a->name() + " is not for this machine";
    }

    const bool valid = std::any_of(a->certificates.begin(), a->certificates.end(),
                                   [&](const AccountCertificate& c)
                                   {
                                       return c.fingerprint() == key && c.valid(now);
                                   });
    return valid ? std::string() : a->name() + "'s certificate has ended or is not valid yet";
}

std::string Trust::approvalProblem(std::string_view right, std::string_view publicKey, base::TimePoint now) const
{
    if (!m_file)
    {
        return "there is no trust file yet";
    }

    const std::string key = KeyFingerprint::of(publicKey);
    const Account* a = m_file->holder(key);

    if (!a)
    {
        return "this key belongs to no account in the trust file";
    }

    if (!a->allows(right))
    {
        return a->name() + " may not approve this: it needs the right '" + std::string(right) + "'";
    }

    const bool valid = std::any_of(a->certificates.begin(), a->certificates.end(),
                                   [&](const AccountCertificate& c)
                                   {
                                       return c.fingerprint() == key && c.valid(now);
                                   });
    return valid ? std::string() : a->name() + "'s certificate has ended or is not valid yet";
}

} // namespace updraft
