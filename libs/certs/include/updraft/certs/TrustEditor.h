// +--------------------------------------------------------------------------------------------------+
// | File:        TrustEditor.h                                                                       |
// | Description: Changes a fleet's trust file and signs it with the root.                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/certs/Issuer.h"
#include "updraft/certs/Renewal.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs
{

// Changes a fleet's trust file and signs it with the root. Each change returns "" or why it can't be made, and changes
// nothing then.
class UPDRAFT_CERTS_EXPORT TrustEditor
{
public:
    // `json` and `sig`: the file as it is published, both "" for a new fleet. nullopt when this root did not sign it.
    static std::optional<TrustEditor> open(Issuer root, std::string_view json, std::string_view sig, std::string* why);

    struct Entry
    {
        Account::Kind kind = Account::Kind::Person;
        std::string label;
        std::vector<std::string> may;
        std::vector<std::string> machines; // none = every machine
    };

    // A new account for whoever made the request.
    std::string add(const Request& request, const Entry& who, Issuer::Validity v);
    // The second certificate of an account that is there; rights and scope stay as they are.
    std::string renew(const Request& request, Issuer::Validity v);
    // The same for one that proves itself (Renewal::provenBy). The certificate it proves itself with stays; an older
    // one is cleared away.
    std::string renew(const Renewal& renewal, Issuer::Validity v);
    // For a key that was stolen: the account is revoked, and `request`, which has another id, gets its rights, scope
    // and label. A new id, because whoever had the key may have used up the old one's serials.
    std::string replace(const std::string& id, const Request& request, Issuer::Validity v);
    // Ends a certificate that has been replaced. The last one is not dropped: that is what revoking an account is for.
    std::string drop(const std::string& id, const std::string& fingerprint);
    std::string revoke(const std::string& id); // off the list at once, and the id is never used again
    std::string allow(const std::string& id, std::vector<std::string> may);
    std::string reach(const std::string& id,
                      std::vector<std::string> machines); // which machines it is for; none = every machine
    std::string twoPeople(std::vector<std::string> actions);
    // A manifest that stays good after the certificate that signed it has ended; or a grant for software (Catalog.h).
    std::string keep(DocumentKind kind, const std::string& sha256);

    struct Manifest
    {
        std::string json;
        std::string signature;
        DocumentKind kind = DocumentKind::Release;
    };

    static bool approvedBy(const Account& a, const Manifest& m); // with a certificate listed now, and allowed to
    // Those that `id` signed with a certificate listed now, ended ones too: how many are new. Before its certificates
    // change.
    int keepReleasesOf(const std::string& id, const std::vector<Manifest>& releases);
    // Takes them back, for a key that turned out to be stolen: how many.
    int forgetReleasesOf(const std::string& id, const std::vector<Manifest>& releases);
    // Another root from here on. The accounts keep their keys, and their certificates are made anew with the same
    // dates.
    std::string changeRoot(Issuer next, RootChain* chain);

    const TrustFile& file() const { return m_file; }

    struct Signed
    {
        std::string json;
        std::string signature;
    };

    std::optional<Signed> finish(base::TimePoint now, std::string* why); // with the next serial

private:
    explicit TrustEditor(Issuer root)
        : m_root(std::move(root))
    {}

    Account* find(const std::string& id);
    static bool reissue(Account* account, const Issuer& root, std::string* why); // its certificates, by another root
    std::string certify(Account* a, const Request& request, Issuer::Validity v);
    std::string change(TrustFile next); // taken over when it is one that agents would take

    Issuer m_root;
    TrustFile m_file;
};

} // namespace updraft::certs
