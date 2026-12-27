#include "updraft/certs/TrustEditor.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/Signatures.h"

#include <algorithm>

namespace updraft::certs
{

namespace
{

constexpr std::chrono::minutes kClockLeeway
{
    5
}; // a machine whose clock is a little behind takes the file all the same

}

std::optional<TrustEditor> TrustEditor::open(Issuer root, std::string_view json, std::string_view sig, std::string* why)
{
    if (root.certificate().kind() != Certificate::Kind::Root)
    {
        if (why)
        {
            *why = "only the root approves a trust file";
        }

        return std::nullopt;
    }

    TrustEditor e(std::move(root));

    if (json.empty() && sig.empty())
    {
        return e;
    }

    const Certificate& c = e.m_root.certificate();
    Trust published(c.key(), Certificate::checkedBy(c));

    if (published.take(json, sig, why) != Trust::Taken::Changed)
    {
        return std::nullopt;
    }

    e.m_file = *published.file();
    return e;
}

Account* TrustEditor::find(const std::string& id)
{
    const auto it = std::find_if(m_file.accounts.begin(), m_file.accounts.end(),
                                 [&](const Account& a)
                                 {
                                     return a.id == id;
                                 });
    return it == m_file.accounts.end() ? nullptr : &*it;
}

std::string TrustEditor::change(TrustFile next)
{
    TrustFile checked = next;
    ++checked.serial; // as finish() will number it: a new file has none yet

    if (std::string bad = checked.problem(); !bad.empty())
    {
        return bad;
    }

    m_file = std::move(next);
    return {};
}

std::string TrustEditor::certify(Account* a, const Request& request, Issuer::Validity v)
{
    const bool service = a->kind == Account::Kind::Service;
    // Only a fleet server vouches for machines: a build or activation service has no reason to.
    const bool server = service && !a->allows(Right::kRelease) && !a->allows(Right::kActivation);
    std::string why;
    const auto c = m_root.issue(request, { Certificate::kindFor(a->kind), v, server }, &why);

    if (!c)
    {
        return why;
    }

    a->certificates.push_back(c->forTrustFile());
    return {};
}

std::string TrustEditor::add(const Request& request, const Entry& who, Issuer::Validity v)
{
    if (find(request.name()))
    {
        return request.name() + " has an account already: renew it instead";
    }

    if (request.key() == m_root.certificate().key())
    {
        return "the root's own key approves the trust file and nothing else";
    }

    Account a;
    a.id = request.name();
    a.label = who.label;
    a.kind = who.kind;
    a.may = who.may;
    a.machines = who.machines;
    a.allMachines = who.machines.empty();

    if (!Account::validId(a.id))
    {
        return "an account's id has 1 to 64 lower-case letters, digits, '-', '_' and '.', and starts with a letter or digit";
    }

    if (std::string bad = certify(&a, request, v); !bad.empty())
    {
        return bad;
    }

    TrustFile next = m_file;
    next.accounts.push_back(std::move(a));
    return change(std::move(next));
}

std::string TrustEditor::renew(const Request& request, Issuer::Validity v)
{
    const Account* there = find(request.name());

    if (!there)
    {
        return "there is no account " + request.name();
    }

    Account a = *there;
    std::erase_if(a.certificates,
                  [&](const AccountCertificate& c)
                  {
                      return c.until <= v.from;
                  }); // ended: counts nowhere any more

    if (a.certificates.size() >= Account::kMaxCertificates)
    {
        return a.id + " has two certificates already: drop the older one first";
    }

    if (std::string bad = certify(&a, request, v); !bad.empty())
    {
        return bad;
    }

    TrustFile next = m_file;
    *std::find_if(next.accounts.begin(), next.accounts.end(),
                  [&](const Account& x)
                  {
                      return x.id == a.id;
                  }) = a;
    return change(std::move(next));
}

std::string TrustEditor::renew(const Renewal& renewal, Issuer::Validity v)
{
    const AccountCertificate* by = renewal.provenBy(m_file);

    if (!by)
    {
        return "nothing proves that the request is " + renewal.account() + "'s own";
    }

    const TrustFile before = m_file;

    const std::string present = by->fingerprint();
    Account* a = find(renewal.account());
    if (a->certificates.size() > 1)
    {
        std::erase_if(a->certificates,
                      [&](const AccountCertificate& c)
                      {
                          return c.fingerprint() != present;
                      });
    }

    const std::string bad = renew(renewal.request(), v);

    if (!bad.empty())
    {
        m_file = before;
    }

    return bad;
}

std::string TrustEditor::replace(const std::string& id, const Request& request, Issuer::Validity v)
{
    const Account* there = find(id);

    if (!there)
    {
        return "there is no account " + id;
    }

    if (request.name() == id)
    {
        return "ask for the new certificate under another id: the old one ends for good";
    }

    const Account a = *there;
    const TrustFile before = m_file;
    std::string bad = revoke(id);

    if (bad.empty())
    {
        bad = add(request, { a.kind, a.label, a.may, a.machines }, v);
    }

    if (!bad.empty())
    {
        m_file = before;
    }

    return bad;
}

std::string TrustEditor::drop(const std::string& id, const std::string& fingerprint)
{
    Account* a = find(id);

    if (!a)
    {
        return "there is no account " + id;
    }

    const auto c = std::find_if(a->certificates.begin(), a->certificates.end(),
                                [&](const AccountCertificate& x)
                                {
                                    return x.fingerprint() == fingerprint;
                                });

    if (c == a->certificates.end())
    {
        return id + " has no certificate with that key";
    }

    if (a->certificates.size() == 1)
    {
        return "that is the only certificate of " + id + ": revoke the account instead";
    }

    a->certificates.erase(c);
    return {};
}

std::string TrustEditor::revoke(const std::string& id)
{
    if (!find(id))
    {
        return "there is no account " + id;
    }

    TrustFile next = m_file;
    std::erase_if(next.accounts,
                  [&](const Account& a)
                  {
                      return a.id == id;
                  });
    next.revoked.push_back(id);
    return change(std::move(next));
}

std::string TrustEditor::allow(const std::string& id, std::vector<std::string> may)
{
    if (!find(id))
    {
        return "there is no account " + id;
    }

    TrustFile next = m_file;

    for (Account& a : next.accounts)
    {
        if (a.id == id)
        {
            a.may = may;
        }
    }

    return change(std::move(next));
}

std::string TrustEditor::reach(const std::string& id, std::vector<std::string> machines)
{
    if (!find(id))
    {
        return "there is no account " + id;
    }

    TrustFile next = m_file;

    for (Account& a : next.accounts)
    {
        if (a.id != id)
        {
            continue;
        }

        a.allMachines = machines.empty(); // of automation that is refused
        a.machines = machines;
    }

    return change(std::move(next));
}

std::string TrustEditor::twoPeople(std::vector<std::string> actions)
{
    TrustFile next = m_file;
    next.twoPersonActions = std::move(actions);
    return change(std::move(next));
}

std::string TrustEditor::keep(DocumentKind kind, const std::string& sha256)
{
    TrustFile next = m_file;
    std::vector<std::string>& kept = kind == DocumentKind::Grant ? next.keptGrants : next.keptReleases;

    if (std::find(kept.begin(), kept.end(), sha256) != kept.end())
    {
        return {};
    }

    kept.push_back(sha256);
    return change(std::move(next));
}

bool TrustEditor::approvedBy(const Account& a, const Manifest& m)
{
    const auto signatures = a.allows(m.kind == DocumentKind::Grant ? Right::kGrant : Right::kRelease)
                                ? Signatures::parse(m.signature, nullptr)
                                : std::nullopt;

    if (!signatures)
    {
        return false;
    }

    return std::any_of(signatures->list.begin(), signatures->list.end(),
                       [&](const Signature& s)
                       {
                           return std::any_of(a.certificates.begin(), a.certificates.end(),
                                              [&](const AccountCertificate& c)
                                              {
                                                  return s.verify(m.kind, m.json, c.key);
                                              });
                       });
}

int TrustEditor::keepReleasesOf(const std::string& id, const std::vector<Manifest>& releases)
{
    const auto count = [this]
    {
        return m_file.keptReleases.size() + m_file.keptGrants.size();
    };

    const std::size_t before = count();
    const Account* there = find(id);

    if (!there)
    {
        return 0;
    }

    const Account a = *there; // keep() puts another file in the place of this one
    for (const Manifest& m : releases)
    {
        if (approvedBy(a, m) && !keep(m.kind, base::Crypto::sha256Hex(m.json)).empty())
        {
            break;
        }
    }

    return int(count() - before);
}

int TrustEditor::forgetReleasesOf(const std::string& id, const std::vector<Manifest>& releases)
{
    int gone = 0;

    const Account* a = m_file.find(id);
    for (const Manifest& m : releases)
    {
        if (a && approvedBy(*a, m))
        {
            gone += int(std::erase(m.kind == DocumentKind::Grant ? m_file.keptGrants : m_file.keptReleases,
                                   base::Crypto::sha256Hex(m.json)));
        }
    }

    return gone;
}

std::string TrustEditor::changeRoot(Issuer next, RootChain* chain)
{
    TrustFile f = m_file;
    std::string why;

    for (Account& a : f.accounts)
    {
        for (AccountCertificate& c : a.certificates)
        {
            const auto old = Certificate::parse(c.x509, &why);
            const auto made = old ? next.reissue(*old, &why) : std::nullopt;

            if (!made)
            {
                return a.id + ": " + why;
            }

            c = made->forTrustFile();
        }
    }

    if (why = m_root.handOver(next, chain); !why.empty())
    {
        return why;
    }

    m_file = std::move(f);
    m_root = std::move(next);
    return {};
}

std::optional<TrustEditor::Signed> TrustEditor::finish(base::TimePoint now, std::string* why)
{
    TrustFile next = m_file;
    ++next.serial;
    next.issued = std::chrono::floor<std::chrono::seconds>(now) - kClockLeeway;

    Signed out
    {
        next.dump(),
        {}
    };

    out.signature = m_root.approveTrust(out.json);

    // What is handed out is what a machine takes.
    const Certificate& c = m_root.certificate();
    Trust machine(c.key(), Certificate::checkedBy(c));
    if (machine.take(out.json, out.signature, why) != Trust::Taken::Changed)
    {
        return std::nullopt;
    }

    m_file = std::move(next);
    return out;
}

} // namespace updraft::certs
