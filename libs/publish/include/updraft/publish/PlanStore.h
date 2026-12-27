// +--------------------------------------------------------------------------------------------------+
// | File:        PlanStore.h                                                                         |
// | Description: The rollout plans on this computer, one <id>.json each (owner-only: a plan can hold |
// |              a script).                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/Export.h"
#include "updraft/rollout/Plan.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::publish
{

// The rollout plans on this computer, one <id>.json each (owner-only: a plan can hold a script). The console and
// updraftctl share a folder, so either can go on with a plan the other made.
class UPDRAFT_PUBLISH_EXPORT PlanStore
{
public:
    struct Entry
    {
        std::string file;                  // the file's name
        std::optional<rollout::Plan> plan; // empty when the file was refused...
        std::string error;                 // ...and why
    };

    explicit PlanStore(std::string dir)
        : m_dir(std::move(dir))
    {}

    static std::string defaultDir(); // per user

    const std::string& dir() const { return m_dir; }

    std::vector<Entry> list() const; // newest plan first, then the refused files
    std::optional<rollout::Plan> load(const std::string& id, std::string* why = nullptr) const;
    // Writes the plan and raises its revision. Refused when the file changed since this copy was read (another window
    // or updraftctl advanced it), and when the plan does not read back.
    bool save(rollout::Plan* p, std::string* why = nullptr) const;
    bool remove(const std::string& id, std::string* why = nullptr) const;

private:
    std::string path(const std::string& id) const { return m_dir + "/" + id + ".json"; }

    std::string m_dir;
};

} // namespace updraft::publish
