// +--------------------------------------------------------------------------------------------------+
// | File:        Catalog.h                                                                           |
// | Description: catalog.json: the software a fleet offers, for people to look through.              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Export.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Trust.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft
{

// catalog.json: the software a fleet offers, for people to look through. The fleet server signs it, or a person (right
// `software`). It can only offer what the grants in it allow. Parsing checks the whole of it or refuses it; whether a
// grant counts here is said by grantOf().
class UPDRAFT_MODEL_EXPORT Catalog
{
public:
    static constexpr const char* kName = "catalog.json";
    static constexpr std::size_t kMaxBytes = 2 * 1024 * 1024;
    static constexpr std::size_t kMaxPackages = 2000;
    static constexpr std::size_t kMaxCategories = 100;
    static constexpr std::size_t kMaxCollections = 100;
    static constexpr std::size_t kMaxTags = 20;
    static constexpr std::size_t kMaxAudience = 50;
    static constexpr int kMaxValidDays = 3650;

    struct Category
    {
        std::string id;
        std::string name;
        std::string parent; // "" = at the top; never deeper than two
    };

    struct Collection
    {
        std::string id;
        std::string name;
        std::string summary;
        std::vector<std::string> packages;
    };

    struct UPDRAFT_MODEL_EXPORT Package
    {
        std::string id;
        std::string name;
        std::string summary;
        std::string description;
        std::string publisher;
        std::string homepage;
        std::string category;
        // the SHA-256 of its picture, twice (SoftwareIcon)
        std::string icon;
        std::string iconPlain;
        // platforms: none = wherever there is a release
        std::vector<std::string> tags;
        std::vector<std::string> platforms;
        std::vector<std::string> audience; // host groups and categories ("role.kiosk") it is for, none = everyone
        bool listed = true;                // people see it; else it is only pushed
        bool approval = false;             // people ask for it instead of installing it
        bool removable = true;             // people may remove it again
        std::string grant;                 // the text that was signed
        std::string grantSignatures;       // as in a .sig file

        bool runsOn(std::string_view platform) const;
        bool isFor(const std::vector<std::string>& groups) const;
    };

    static std::optional<Catalog> parse(std::string_view json, std::string* why);
    std::string dump() const;
    std::string problem() const;                              // what parse() would say about it; for whoever makes one
    static std::string beside(const std::string& policyPath); // "a/channels.json" -> "a/catalog.json"

    const Package* find(std::string_view id) const;
    const Category* category(std::string_view id) const;

    bool expired(base::TimePoint now) const { return expires && now >= *expires; }

    // The grant of a package, when somebody who may give one signed it for this machine; else *why. `machineId` "": for
    // whoever publishes.
    static std::optional<Grant> grantOf(const Package& p, const Trust& trust, std::string_view machineId,
                                        base::TimePoint now, std::string* why);
    static std::optional<Grant> grantIn(
        const Package& p,
        std::string*
            why); // the same without its signatures: only where they were looked at before, or where it can only forbid
    static bool validWord(std::string_view word); // ids of categories and collections, tags, audiences

    std::int64_t serial = 0;
    base::TimePoint issued{};
    std::optional<base::TimePoint> expires;
    int validDays = 0; // each signing makes it good for so long; 0 = for ever
    std::vector<Category> categories;
    std::vector<Collection> collections;
    std::vector<Package> packages;

private:
    static base::Json packageJson(const Package& package);
};

} // namespace updraft
