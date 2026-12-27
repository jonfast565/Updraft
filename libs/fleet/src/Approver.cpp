#include "updraft/fleet/Approver.h"

#include "updraft/fleet/Rights.h"

#include <algorithm>

namespace updraft::fleet
{

std::string Approver::name() const
{
    if (!label.empty())
    {
        return label;
    }

    return account.empty() ? "unknown key " + KeyFingerprint::shortForm(fingerprint) : account;
}

Approver Approver::of(const Trust& trust, std::string_view fingerprint)
{
    const Account* a = trust.file() ? trust.file()->holder(fingerprint) : nullptr;

    if (!a)
    {
        return { {}, {}, std::string(fingerprint) };
    }

    const auto hasFingerprint = [&](const AccountCertificate& one)
    {
        return one.fingerprint() == fingerprint;
    };

    const auto c = std::find_if(a->certificates.begin(), a->certificates.end(), hasFingerprint);
    return { a->id, a->label, std::string(fingerprint), c == a->certificates.end() ? std::string() : c->key };
}

} // namespace updraft::fleet
