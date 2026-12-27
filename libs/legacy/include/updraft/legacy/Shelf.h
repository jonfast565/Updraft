// +--------------------------------------------------------------------------------------------------+
// | File:        Shelf.h                                                                             |
// | Description: The software somebody can get, as the small clients' windows show it: what of it is |
// |              looked for, in which order, as icons or as a list, and which one is chosen.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/View.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The software somebody can get, as the small clients' windows show it: what of it is looked for, in which order, as
// icons or as a list, and which one is chosen. Both views show the same rows. The Qt windows have the same in
// software_ui::SoftwareShelf.
class UPDRAFT_LEGACY_EXPORT Shelf
{
public:
    using Package = View::Package;

    enum Column
    {
        Name,
        Version,
        Category,
        Publisher,
        State
    }; // of the list

    void fill(std::vector<Package> packages); // keeps what is looked for and chosen

    int count() const { return int(m_shown.size()); }

    const Package& at(int row) const { return m_all[m_shown[std::size_t(row)]]; }

    // Filters: something can be chosen of each, and they go together. The first choice is always all of them.
    enum class By
    {
        Category,
        State,
        Publisher
    };
    static constexpr int kFilters = 3;
    static const char* name(By by);

    const std::vector<std::string>& choices(By by) const
    {
        return m_filters[int(by)].names;
    } // those that something has

    int filter(By by) const { return m_filters[int(by)].chosen; }

    void filter(By by, int index);
    void showAll();               // and nothing is looked for
    std::string narrowed() const; // what is chosen of them: "Design, Installed", or "All Software"

    const std::string& sought() const { return m_sought; }

    static bool has(const std::string& text,
                    const std::string& words); // every word, wherever it is and however it is written
    void seek(const std::string& text); // every word of it is in the name, the publisher, the summary or the tags

    int sorted() const { return m_column; }

    bool descending() const { return m_descending; }

    void sort(int column); // the same one again: the other way round

    bool icons() const { return m_icons; }

    void icons(bool icons) { m_icons = icons; }

    int row() const; // of the chosen one, -1 without
    void choose(int row);
    const Package* chosen() const;
    int starting(const std::string& text) const; // the first row whose name starts so, -1 = none
    // A name in two lines at most, broken at a space where the first is full. What is too long even so is for the
    // caller to cut.
    static std::vector<std::string> wrapped(const std::string& name,
                                            const std::function<bool(const std::string&)>& fits);
    std::string nothing() const; // what to say when there is no row

private:
    struct Filter
    {
        std::vector<std::string> names;
        int chosen = 0;
    };

    void arrange();
    void refill(By by, std::vector<std::string> names);
    bool wanted(const Package& p) const;
    static int compare(const Package& a, const Package& b, int column);

    std::vector<Package> m_all;
    std::vector<std::size_t> m_shown;
    Filter m_filters[kFilters] =
    {
        {
            { "All Software" }
        },
        {
            {
                "Any State", "Available", "Installed", "Updates", "Needs Approval", "Not Available"
            }
        },
        {
            { "Any Publisher" }
        }
    }; // the states as SoftwareOffer::Wanted
    int m_column = Name;
    bool m_descending = false;
    bool m_icons = true;
    // m_chosen: its id
    std::string m_sought;
    std::string m_chosen;
};

} // namespace updraft::legacy
