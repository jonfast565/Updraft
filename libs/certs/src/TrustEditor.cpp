#include "updraft/certs/TrustEditor.h"

#include "updraft/base/Crypto.h"
#include "updraft/model/DocumentKind.h"
#include "updraft/model/Signature.h"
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

    TrustEditor editor(std::move(root));

    if (json.empty() && sig.empty())
    {
        return editor;
    }

    const Certificate& certificate = editor.m_root.certificate();
    Trust published(certificate.key(), Certificate::checkedBy(certificate));

    if (published.take(json, sig, why) != Trust::Taken::Changed)
    {
        return std::nullopt;
    }

    editor.m_file = *published.file();
    return editor;
}

Account* TrustEditor::find(const std::string& id)
{
    const auto hasId = [&](const Account& a)
    {
        return a.id == id;
    };

    const auto it = std::ranges::find_if(m_file.accounts, hasId);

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
    const auto issued = m_root.issue(request, { Certificate::kindFor(a->kind), v, server }, &why);

    if (!issued)
    {
        return why;
    }

    a->certificates.push_back(issued->forTrustFile());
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

    Account account;
    account.id = request.name();
    account.label = who.label;
    account.kind = who.kind;
    account.may = who.may;
    account.machines = who.machines;
    account.allMachines = who.machines.empty();

    if (!Account::validId(account.id))
    {
        return "an account's id has 1 to 64 lower-case letters, digits, '-', '_' and '.', and starts with a letter or digit";
    }

    if (std::string bad = certify(&account, request, v); !bad.empty())
    {
        return bad;
    }

    TrustFile next = m_file;

    next.accounts.push_back(std::move(account));
    return change(std::move(next));
}

std::string TrustEditor::renew(const Request& request, Issuer::Validity v)
{
    const Account* there = find(request.name());

    if (!there)
    {
        return "there is no account " + request.name();
    }

    Account account = *there;

    const auto matches = [&](const AccountCertificate& c)
    {
        return c.until <= v.from;
    };

    std::erase_if(account.certificates,
                  matches); // ended: counts nowhere any more

    if (account.certificates.size() >= Account::kMaxCertificates)
    {
        return account.id + " has two certificates already: drop the older one first";
    }

    if (std::string bad = certify(&account, request, v); !bad.empty())
    {
        return bad;
    }

    TrustFile next = m_file;

    const auto hasId = [&](const Account& x)
    {
        return x.id == account.id;
    };

    *std::ranges::find_if(next.accounts, hasId) = account;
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
    Account* account = find(renewal.account());
    if (account->certificates.size() > 1)
    {
        const auto matches = [&](const AccountCertificate& c)
        {
            return c.fingerprint() != present;
        };

        std::erase_if(account->certificates, matches);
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

    const Account account = *there;
    const TrustFile before = m_file;
    std::string bad = revoke(id);

    if (bad.empty())
    {
        bad = add(request, { account.kind, account.label, account.may, account.machines }, v);
    }

    if (!bad.empty())
    {
        m_file = before;
    }

    return bad;
}

std::string TrustEditor::drop(const std::string& id, const std::string& fingerprint)
{
    Account* account = find(id);

    if (!account)
    {
        return "there is no account " + id;
    }

    const auto hasFingerprint = [&](const AccountCertificate& x)
    {
        return x.fingerprint() == fingerprint;
    };

    const auto found = std::ranges::find_if(account->certificates, hasFingerprint);

    if (found == account->certificates.end())
    {
        return id + " has no certificate with that key";
    }

    if (account->certificates.size() == 1)
    {
        return "that is the only certificate of " + id + ": revoke the account instead";
    }

    account->certificates.erase(found);
    return {};
}

std::string TrustEditor::revoke(const std::string& id)
{
    if (!find(id))
    {
        return "there is no account " + id;
    }

    TrustFile next = m_file;

    const auto hasId = [&](const Account& a)
    {
        return a.id == id;
    };

    std::erase_if(next.accounts, hasId);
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

    if (std::ranges::find(kept, sha256) != kept.end())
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

    const auto matches = [&](const Signature& s)
    {
        const auto files = [&](const AccountCertificate& c)
        {
            return s.verify(m.kind, m.json, c.key);
        };

        return std::ranges::any_of(a.certificates, files);
    };

    return std::ranges::any_of(signatures->list, matches);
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

    const Account account = *there; // keep() puts another file in the place of this one
    for (const Manifest& m : releases)
    {
        if (approvedBy(account, m) && !keep(m.kind, base::Crypto::sha256Hex(m.json)).empty())
        {
            break;
        }
    }

    return int(count() - before);
}

int TrustEditor::forgetReleasesOf(const std::string& id, const std::vector<Manifest>& releases)
{
    int gone = 0;

    const Account* account = m_file.find(id);
    for (const Manifest& m : releases)
    {
        if (account && approvedBy(*account, m))
        {
            gone += int(std::erase(m.kind == DocumentKind::Grant ? m_file.keptGrants : m_file.keptReleases,
                                   base::Crypto::sha256Hex(m.json)));
        }
    }

    return gone;
}

bool TrustEditor::reissue(Account* account, const Issuer& root, std::string* why)
{
    for (AccountCertificate& certificate : account->certificates)
    {
        const auto old = Certificate::parse(certificate.x509, why);
        const auto made = old ? root.reissue(*old, why) : std::nullopt;

        if (!made)
        {
            return false;
        }

        certificate = made->forTrustFile();
    }

    return true;
}

std::string TrustEditor::changeRoot(Issuer next, RootChain* chain)
{
    TrustFile file = m_file;
    std::string why;

    for (Account& account : file.accounts)
    {
        if (!reissue(&account, next, &why))
        {
            return account.id + ": " + why;
        }
    }

    if (why = m_root.handOver(next, chain); !why.empty())
    {
        return why;
    }

    m_file = std::move(file);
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
    const Certificate& certificate = m_root.certificate();
    Trust machine(certificate.key(), Certificate::checkedBy(certificate));
    if (machine.take(out.json, out.signature, why) != Trust::Taken::Changed)
    {
        return std::nullopt;
    }

    m_file = std::move(next);
    return out;
}

} // namespace updraft::certs
