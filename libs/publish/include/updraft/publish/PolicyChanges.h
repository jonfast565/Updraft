// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyChanges.h                                                                     |
// | Description: Changes to a policy as data: what `updraftctl policy`, a rollout's ring and a fleet |
// |              server that signs for people all go through.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Trust.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/PolicyEditor.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// Changes to a policy as data: what `updraftctl policy`, a rollout's ring and a fleet server that signs for people all
// go through. A list is made as a whole or not at all.
//
//   [{"do": "promote", "product": "app", "channel": "stable", "version": "2.0.0", "rollout": 5}, {"do": "pin", ...}]
class UPDRAFT_PUBLISH_EXPORT PolicyChanges
{
public:
    static constexpr std::size_t kMax = 200;
    // Every one has a known name and nothing but the fields that belong to it, of the right type.
    static std::optional<PolicyChanges> parse(const base::Json& list, std::string* why);

    // One more; `change` holds "do" and its fields. For the callers in this program: a mistake shows when it is
    // applied.
    PolicyChanges& add(base::Json change)
    {
        m_list.push_back(std::move(change));
        return *this;
    }

    bool empty() const { return m_list.empty(); }

    base::Json toJson() const { return base::Json(m_list); }

    // "" or why not; then `editor` is as it was.
    std::string apply(PolicyEditor* editor, std::vector<std::string>* warnings = nullptr) const;
    // Why machines would not take a person's word in it, "" = they would, or there is none.
    std::string unproven(const Trust& trust, base::TimePoint now) const;
    bool only(std::string_view what) const; // one change, and it is this one
    std::string describe() const; // for a record: "promote app 2.0.0 (channel stable, rollout 5); pin app ..."

private:
    static std::string problem(const base::Json& c);
    static std::string describeOne(const base::Json& change);

    base::Json::Array m_list;
};

} // namespace updraft::publish
