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
    const Account* account = trust.file() ? trust.file()->holder(fingerprint) : nullptr;

    if (!account)
    {
        return { {}, {}, std::string(fingerprint) };
    }

    const auto hasFingerprint = [&](const AccountCertificate& one)
    {
        return one.fingerprint() == fingerprint;
    };

    const auto found = std::find_if(account->certificates.begin(), account->certificates.end(), hasFingerprint);
    return
    {
        account->id, account->label, std::string(fingerprint),
        found == account->certificates.end() ? std::string() : found->key
    };
}

} // namespace updraft::fleet
