#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// What an account may be allowed to do, by name. The actions of commands are "command:<action>"; fleet::Rights has their table.
class UPDRAFT_MODEL_EXPORT Right {
public:
    static constexpr const char *kPolicy = "policy";
    static constexpr const char *kSoftware = "software";
    static constexpr const char *kSettings = "settings";
    static constexpr const char *kRelease = "release";
    static constexpr const char *kGrant = "grant";
    static constexpr const char *kEnrol = "enrol";
    static constexpr const char *kProtectedSettings = "protected-settings";
    static constexpr const char *kUnlimitedTime = "unlimited-time";   // sessions and rights for longer than the usual limits
    static constexpr const char *kActivation = "activation";
    static bool wellFormed(std::string_view right);   // one this version does not know may be too
    static bool known(std::string_view right);        // one of those above; commands are fleet::Rights' to know
    static std::string forCommand(std::string_view action) { return "command:" + std::string(action); }
    // Why an account of that kind can't hold these rights together; "" = it can. Rights unknown here are left alone: they grant nothing.
    static std::string serviceProblem(const std::vector<std::string> &rights);
    static std::string personProblem(const std::vector<std::string> &rights);
    static std::string automationProblem(const std::vector<std::string> &rights);   // here an unknown one is refused, too
    static bool automatic(std::string_view right);   // one that automation can hold: a command that fleet::Rights marks for it
};

// One certificate of an account. `key`, `from` and `until` repeat what `x509` says, for clients that can't read it.
struct UPDRAFT_MODEL_EXPORT AccountCertificate {
    std::string key;                 // 32 raw bytes
    base::TimePoint from{}, until{};
    std::string x509;                // DER
    std::string fingerprint() const;
    bool valid(base::TimePoint now) const { return from <= now && now < until; }
    // A request for the next one is prepared this long before the end; from the second on, a person is told more plainly.
    static constexpr std::chrono::hours kLasts{90 * 24};
    static constexpr std::chrono::hours kRenewBefore{30 * 24};
    static constexpr std::chrono::hours kUrgent{7 * 24};
};

// One signer of a fleet: a person, a service such as a fleet server, or automation: a key on the fleet server that signs commands without a person,
// for machines the root named and not for long. Rights and scope belong to it, not to its certificates.
struct UPDRAFT_MODEL_EXPORT Account {
    enum class Kind { Service, Person, Automation };
    static constexpr std::size_t kMaxId = 64;
    static constexpr std::size_t kMaxCertificates = 2;
    static constexpr std::size_t kMaxRights = 64;
    static constexpr std::size_t kMaxMachines = 5000;
    static constexpr std::size_t kMaxAutomated = 50;   // different machines, over all automation accounts together

    std::string id, label;
    Kind kind = Kind::Person;
    std::vector<AccountCertificate> certificates;   // the older first
    std::vector<std::string> may;
    bool allMachines = true;
    std::vector<std::string> machines;              // when not all

    bool allows(std::string_view right) const;
    bool covers(std::string_view machineId) const;
    std::string name() const { return label.empty() ? id : label; }
    base::TimePoint until() const;                  // the end of its last certificate
    static bool validId(std::string_view id);
    static std::string kindName(Kind k);
    static std::optional<Kind> kindFrom(std::string_view name);
    // How long a certificate is made for, and how long before its end that is worth telling.
    static std::chrono::hours lasts(Kind k) { return k == Kind::Automation ? std::chrono::hours(30 * 24) : AccountCertificate::kLasts; }
    static std::chrono::hours renewBefore(Kind k) { return k == Kind::Automation ? AccountCertificate::kUrgent : AccountCertificate::kRenewBefore; }
    // A revoked key counts, on a machine that hears nothing, until its certificate ends. So whoever may run code can have one for a shorter time,
    // and its renewals stay that short.
    static constexpr std::chrono::hours kShort{30 * 24};
    static constexpr std::chrono::hours kRenewShortBefore{10 * 24};
    bool runsCode() const;                          // it may sign commands
    bool isShort() const;                           // it runs code, and its last certificate was made for no longer than that
    std::chrono::hours nextLasts() const { return isShort() ? kShort : lasts(kind); }
    std::chrono::hours renewBefore() const { return isShort() && kind != Kind::Automation ? kRenewShortBefore : renewBefore(kind); }
    static constexpr std::chrono::hours kLongestAutomation{31 * 24};   // with a day for clocks that are behind
};

// trust.json: who may tell the machines of a fleet what to do. Only the root signs it (docs/central-control.md). Parsing checks the
// whole of it or refuses it; whether the certificates are what the file says is checked by libs/certs, where there is X.509.
class UPDRAFT_MODEL_EXPORT TrustFile {
public:
    static constexpr const char *kName = "trust.json";
    static constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    static constexpr std::size_t kMaxAccounts = 256;
    static constexpr std::size_t kMaxRevoked = 5000;
    static constexpr std::size_t kMaxKept = 8000;

    static std::optional<TrustFile> parse(std::string_view text, std::string *why);
    std::string dump() const;
    std::string problem() const;                                     // what parse() would say about it; for whoever makes one
    // What does not stop a machine from taking the file, but that whoever signs it should know.
    std::vector<std::string> warnings(base::TimePoint now) const;
    static std::string beside(const std::string &policyPath);        // "a/channels.json" -> "a/trust.json"

    const Account *find(std::string_view id) const;
    const Account *holder(std::string_view fingerprint) const;       // the account with that key, whether or not it is still valid
    bool needsTwo(std::string_view action) const;
    bool keepsRelease(std::string_view sha256) const;
    bool keepsGrant(std::string_view sha256) const;

    std::int64_t serial = 0;
    base::TimePoint issued{};
    std::vector<Account> accounts;
    std::vector<std::string> twoPersonActions;                                 // actions of commands that need two people
    std::vector<std::string> revoked;                                // ids that may not be used again
    std::vector<std::string> keptReleases;                           // SHA-256 of manifests that outlive their signer's certificate
    std::vector<std::string> keptGrants;                             // the same of grants for software (Catalog.h)
};

} // namespace updraft
