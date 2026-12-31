// +--------------------------------------------------------------------------------------------------+
// | File:        Chosen.h                                                                            |
// | Description: The packages of the catalogue this machine has, or is about to get, because         |
// |              somebody chose them: a person at it, or whoever signed an install.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent_config/ProductConfig.h"
#include "updraft/base/Json.h"
#include "updraft/base/Time.h"
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/state/StateDb.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

namespace updraft::agent
{

// The packages of the catalogue this machine has, or is about to get, because somebody chose them: a person at it, or
// whoever signed an install. From then on the agent treats one like a product of agent.json. The rest of the catalogue
// is only offered.
class UPDRAFT_AGENT_EXPORT Chosen
{
public:
    enum class By
    {
        Person,
        Fleet
    };

    struct Entry
    {
        std::string id;
        By by = By::Person;
        std::string name; // as the catalogue called it: still there to show when it no longer does
        base::TimePoint since{};
        std::string systemVersion; // of a system package: what its package manager said last
        ProductConfig product;     // `package` set: a system package
    };

    explicit Chosen(StateDb& db)
        : m_db(db)
    {}

    Chosen(const Chosen&) = delete;
    Chosen& operator=(const Chosen&) = delete;
    bool load(std::string* err);

    // Entries stay where they are until forgotten: an address may be kept as long as a job runs.
    const Entry* find(const std::string& id) const;
    std::vector<const Entry*> all() const;
    // Chosen now, or once more: by the fleet wins over by a person. `systemName`: for this machine's package manager,
    // "" = a release.
    const Entry* add(const Catalog::Package& p, const Grant& g, By by, const std::string& systemName,
                     base::TimePoint now);
    void setSystemVersion(const std::string& id, const std::string& version);
    void forget(const std::string& id);

    static const char* byName(By by) { return by == By::Fleet ? "fleet" : "person"; }

private:
    void save();
    static base::Json toJson(const Entry& e);
    static std::unique_ptr<Entry> read(const std::string& id, const base::Json& o);

    StateDb& m_db;
    std::map<std::string, std::unique_ptr<Entry>> m_entries;
};

} // namespace updraft::agent
