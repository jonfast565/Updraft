#pragma once
#include "updraft/certs/Issuer.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::certs {

// Changes a fleet's trust file and signs it with the root. Each change returns "" or why it can't be made, and changes nothing then.
class UPDRAFT_CERTS_EXPORT TrustEditor {
public:
    // `json` and `sig`: the file as it is published, both "" for a new fleet. nullopt when this root did not sign it.
    static std::optional<TrustEditor> open(Issuer root, std::string_view json, std::string_view sig, std::string *why);

    struct Entry {
        Account::Kind kind = Account::Kind::Person;
        std::string label;
        std::vector<std::string> may;
        std::vector<std::string> machines;   // none = every machine
    };
    // A new account for whoever made the request.
    std::string add(const Request &request, const Entry &who, Issuer::Validity v);
    // The second certificate of an account that is there; rights and scope stay as they are.
    std::string renew(const Request &request, Issuer::Validity v);
    // Ends a certificate that has been replaced. The last one is not dropped: that is what revoking an account is for.
    std::string drop(const std::string &id, const std::string &fingerprint);
    std::string revoke(const std::string &id);   // off the list at once, and the id is never used again
    std::string allow(const std::string &id, std::vector<std::string> may);
    std::string twoPeople(std::vector<std::string> actions);
    std::string keepRelease(const std::string &sha256);   // a manifest that stays good whoever signed it

    const TrustFile &file() const { return m_file; }
    struct Signed { std::string json, signature; };
    std::optional<Signed> finish(base::TimePoint now, std::string *why);   // with the next serial

private:
    explicit TrustEditor(Issuer root) : m_root(std::move(root)) {}
    Account *find(const std::string &id);
    std::string certify(Account *a, const Request &request, Issuer::Validity v);
    std::string change(TrustFile next);          // taken over when it is one that agents would take

    Issuer m_root;
    TrustFile m_file;
};

} // namespace updraft::certs
