// +--------------------------------------------------------------------------------------------------+
// | File:        FilePart.h                                                                          |
// | Description: Keeps a file's content as the fleet set it, putting the earlier one away so it can  |
// |              be restored.                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/SystemServices.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

#include <memory>
#include <string>
#include <vector>

// Services and files, as SystemKeeper reads and changes them.
namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT FilePart : public SystemPart
{
public:
    static constexpr std::int64_t kMost = 1 << 20; // of a file that would be replaced: it has to be put away first

    // `store`: where files from before are kept, for the agent alone. `own`: files and folders of Updraft's, which stay
    // as they are.
    FilePart(std::string store, std::vector<std::string> own, std::shared_ptr<SystemServices> services)
        : m_store(std::move(store)),
          m_own(std::move(own)),
          m_services(std::move(services))
    {}

    Seen look(const SystemItem& item) override;
    Done keep(const SystemItem& item, const base::Json& now) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

    bool same(const base::Json& a, const base::Json& b) const override
    {
        return a["sha256"] == b["sha256"];
    } // who may read it is not what it says

    void tidy(const std::vector<base::Json>& kept) override;

private:
    static std::string reasonOf(const std::string& why);
    static std::string hash(std::string_view text);

    bool updrafts(const std::string& path) const;
    std::string restart(const std::string& service);
    std::string putBack(const std::string& path, const base::Json& before);
    std::string m_store;
    std::vector<std::string> m_own;
    std::shared_ptr<SystemServices> m_services;
};

} // namespace updraft::agent
