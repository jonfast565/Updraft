// +--------------------------------------------------------------------------------------------------+
// | File:        TrustFile.h                                                                         |
// | Description: trust.json: who may tell the machines of a fleet what to do.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Account.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// trust.json: who may tell the machines of a fleet what to do. Only the root signs it (docs/central-control.md).
// Parsing checks the whole of it or refuses it; whether the certificates are what the file says is checked by
// libs/certs, where there is X.509.
class UPDRAFT_MODEL_EXPORT TrustFile
{
public:
    static constexpr const char* kName = "trust.json";
    static constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    static constexpr std::size_t kMaxAccounts = 256;
    static constexpr std::size_t kMaxRevoked = 5000;
    static constexpr std::size_t kMaxKept = 8000;

    static std::optional<TrustFile> parse(std::string_view text, std::string* why);
    std::string dump() const;
    std::string problem() const; // what parse() would say about it; for whoever makes one
    // What does not stop a machine from taking the file, but that whoever signs it should know.
    std::vector<std::string> warnings(base::TimePoint now) const;
    static std::string beside(const std::string& policyPath); // "a/channels.json" -> "a/trust.json"

    const Account* find(std::string_view id) const;
    const Account*
    holder(std::string_view fingerprint) const; // the account with that key, whether or not it is still valid
    bool needsTwo(std::string_view action) const;
    bool keepsRelease(std::string_view sha256) const;
    bool keepsGrant(std::string_view sha256) const;

    std::int64_t serial = 0;
    base::TimePoint issued{};
    std::vector<Account> accounts;
    std::vector<std::string> twoPersonActions; // actions of commands that need two people
    std::vector<std::string> revoked;          // ids that may not be used again
    std::vector<std::string> keptReleases;     // SHA-256 of manifests that outlive their signer's certificate
    std::vector<std::string> keptGrants;       // the same of grants for software (Catalog.h)

private:
    static std::string rightsProblem(const Account& a);
    static bool addKeys(const Account& account, std::set<std::string>* keys); // false: one is there already
    static std::string together(const TrustFile& f);
    static base::Json strings(const std::vector<std::string>& list);
    static base::Json accountJson(const Account& a);
    void warnOfTwo(const std::string& action, std::vector<std::string>* out) const; // of an action that needs two
};

} // namespace updraft
