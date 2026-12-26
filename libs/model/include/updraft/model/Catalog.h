#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/Signatures.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft {

// What lets one package onto machines: signed by a person (right `grant`), once for each package. Everything else the catalogue says about it
// is text that may be changed without that person. Its number rises, so that one that was withdrawn does not come back.
struct UPDRAFT_MODEL_EXPORT Grant {
    static constexpr std::size_t kMaxBytes = 16 * 1024;
    static constexpr std::size_t kMaxHosts = 32;
    static constexpr std::size_t kMaxLicenses = 32;
    enum class Kind { Withdrawn, Release, System };   // System: a package of the operating system's package manager
    struct Vendor {
        std::vector<std::string> hosts;               // where a pinned download, and every redirect, may come from (lower case)
        std::vector<std::string> licenses;            // accepted for the machines
    };

    std::string package;                              // its id: the product's name in the policy and in commands
    std::int64_t number = 0;
    base::TimePoint issued{};
    Kind kind = Kind::Withdrawn;
    std::string repo;                                 // Release: "owner/name" where releases are on GitHub, else ""
    std::optional<Vendor> vendor;                     // Release: a vendor's installer may run; without it only Updraft packages
    std::map<std::string, std::string> names;         // System: package manager -> what it calls the package

    std::string dump() const;
    static std::optional<Grant> parse(std::string_view json, std::string *why);
    std::string systemName(std::string_view manager) const;   // "" = this manager does not have it

    static bool validId(std::string_view id);                 // letters, digits, . _ -, starting with a letter or digit, at most 80
    static bool validSystemName(std::string_view name);       // plain words only: it goes to a package manager as an argument
    static bool validHost(std::string_view host);
    static const std::vector<std::string> &managers();
};

// catalog.json: the software a fleet offers, for people to look through. The fleet server signs it, or a person (right `software`). It can only
// offer what the grants in it allow. Parsing checks the whole of it or refuses it; whether a grant counts here is said by grantOf().
class UPDRAFT_MODEL_EXPORT Catalog {
public:
    static constexpr const char *kName = "catalog.json";
    static constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    static constexpr std::size_t kMaxPackages = 2000;
    static constexpr std::size_t kMaxCategories = 100;
    static constexpr std::size_t kMaxCollections = 100;
    static constexpr std::size_t kMaxTags = 20;
    static constexpr std::size_t kMaxAudience = 50;
    static constexpr int kMaxValidDays = 3650;

    struct Category {
        std::string id, name;
        std::string parent;                           // "" = at the top; never deeper than two
    };
    struct Collection {
        std::string id, name, summary;
        std::vector<std::string> packages;
    };
    struct UPDRAFT_MODEL_EXPORT Package {
        std::string id, name, summary, description, publisher, homepage, category;
        std::string icon, iconPlain;                  // the SHA-256 of its picture, twice (SoftwareIcon)
        std::vector<std::string> tags, platforms;     // platforms: none = wherever there is a release
        std::vector<std::string> audience;            // host groups and categories ("role.kiosk") it is for, none = everyone
        bool listed = true;                           // people see it; else it is only pushed
        bool approval = false;                        // people ask for it instead of installing it
        bool removable = true;                        // people may remove it again
        std::string grant;                            // the text that was signed
        std::string grantSignatures;                  // as in a .sig file

        bool runsOn(std::string_view platform) const;
        bool isFor(const std::vector<std::string> &groups) const;
    };

    static std::optional<Catalog> parse(std::string_view json, std::string *why);
    std::string dump() const;
    std::string problem() const;                      // what parse() would say about it; for whoever makes one
    static std::string beside(const std::string &policyPath);   // "a/channels.json" -> "a/catalog.json"

    const Package *find(std::string_view id) const;
    const Category *category(std::string_view id) const;
    bool expired(base::TimePoint now) const { return expires && now >= *expires; }

    // The grant of a package, when somebody who may give one signed it for this machine; else *why. `machineId` "": for whoever publishes.
    static std::optional<Grant> grantOf(const Package &p, const Trust &trust, std::string_view machineId, base::TimePoint now, std::string *why);
    static std::optional<Grant> grantIn(const Package &p, std::string *why);   // the same without its signatures: only where they were looked at before, or where it can only forbid
    static bool validWord(std::string_view word);     // ids of categories and collections, tags, audiences

    std::int64_t serial = 0;
    base::TimePoint issued{};
    std::optional<base::TimePoint> expires;
    int validDays = 0;                                // each signing makes it good for so long; 0 = for ever
    std::vector<Category> categories;
    std::vector<Collection> collections;
    std::vector<Package> packages;
};

// The highest number of each package's grant that was seen: older ones count for nothing.
class UPDRAFT_MODEL_EXPORT GrantNumbers {
public:
    bool restore(std::string_view saved);             // false (and nothing taken over) when the record is damaged
    std::string toJson() const;                       // "" while none was seen
    // Whether this one may count; remembers it when it is newer. *news: it was.
    bool take(const Grant &g, bool *news);
    bool operator==(const GrantNumbers &) const = default;

private:
    std::map<std::string, std::int64_t> m_seen;
};

} // namespace updraft
