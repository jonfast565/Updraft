// +--------------------------------------------------------------------------------------------------+
// | File:        CatalogChanges.h                                                                    |
// | Description: Changes to a catalogue as data, as PolicyChanges is for a policy: what `updraftctl  |
// |              catalog`, the console and a fleet server that signs for people go through.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/publish/CatalogEditor.h"

#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace updraft::publish
{

// Changes to a catalogue as data, as PolicyChanges is for a policy: what `updraftctl catalog`, the console and a fleet
// server that signs for people go through. A list is made as a whole or not at all.
//
//   [{"do": "grant", "text": "...", "signatures": "..."}, {"do": "describe", "package": "firefox", "fields":
//   {"category": "browsers"}}]
class UPDRAFT_PUBLISH_EXPORT CatalogChanges
{
public:
    static constexpr std::size_t kMax = 500;
    static std::optional<CatalogChanges> parse(const base::Json& list, std::string* why);

    CatalogChanges& add(base::Json change)
    {
        m_list.push_back(std::move(change));
        return *this;
    }

    bool empty() const { return m_list.empty(); }

    base::Json toJson() const { return base::Json(m_list); }

    // "" or why not; then `editor` is as it was. `trust`: whose grants count.
    std::string apply(CatalogEditor* editor, const Trust& trust, base::TimePoint now) const;
    bool only(std::string_view what) const; // one change, and it is this one
    std::string describe() const;           // for a record: "grant firefox; describe firefox (category)"

private:
    static std::string problem(const base::Json& c);
    static std::string about(const base::Json& c);

    base::Json::Array m_list;
};

} // namespace updraft::publish
