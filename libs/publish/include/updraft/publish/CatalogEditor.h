// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogEditor.h                                                                     |
// | Description: Edits catalog.json, the software a fleet offers.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/base/Time.h"
#include "updraft/model/Catalog.h"
#include "updraft/publish/Export.h"

#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace updraft::publish
{

// Edits catalog.json, the software a fleet offers. Every change checks the whole catalogue with the agent's own parser:
// it returns "" or why not, and then nothing has changed. `finish()` gives it the next serial and signs it.
class UPDRAFT_PUBLISH_EXPORT CatalogEditor
{
public:
    static base::Result<CatalogEditor> parse(std::string_view json); // "": a new one, with the usual categories

    // A new package, or a newer grant for one that is there. Only a grant that a person signed who may (right `grant`)
    // gets in, and never one that is older than what is there: a machine would not take it.
    std::string grant(const std::string& text, const std::string& signatures, const Trust& trust, base::TimePoint now);
    // What people read and who gets it: any member of a package but its id and grant; null takes one away.
    std::string describe(const std::string& package, const base::Json& fields);
    std::string remove(const std::string& package);      // also from its collections; what is installed stays
    std::string setCategory(const Catalog::Category& c); // added, or changed
    std::string removeCategory(const std::string& id);   // refused while something is in it
    std::string setCollection(const Catalog::Collection& c);
    std::string removeCollection(const std::string& id);
    std::string setValidity(int days); // after each signing; 0 = for ever

    // The grant to sign for `package`: its number is higher than any before, also when the package was gone in between.
    std::int64_t nextNumber(const std::string& package, base::TimePoint now) const;

    const Catalog& catalog() const { return m_catalog; }

    struct Signed
    {
        std::string json;
        std::string signature;
        std::int64_t serial = 0;
    };

    std::optional<Signed> finish(std::string_view secretKey, std::string* why, base::TimePoint now = base::Time::now());

private:
    std::string take(Catalog next);
    static std::vector<Catalog::Category> usualCategories();

    Catalog m_catalog;
};

} // namespace updraft::publish
