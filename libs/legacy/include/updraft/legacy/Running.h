// +--------------------------------------------------------------------------------------------------+
// | File:        Running.h                                                                           |
// | Description: The list as the windows show it: what is looked for, which one is chosen, and what  |
// |              became of ending it.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Program.h"
#include "updraft/legacy/Programs.h"

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace updraft::legacy
{

// The list as the windows show it: what is looked for, which one is chosen, and what became of ending it.
class UPDRAFT_LEGACY_EXPORT Running
{
public:
    void fill(std::optional<std::vector<Program>> all); // keeps what is looked for and chosen

    bool known() const { return m_known; } // it was read at least once

    void seek(const std::string& text);

    const std::string& sought() const { return m_sought; }

    std::vector<const Program*> shown() const;
    int row() const; // of the chosen one, -1 without
    void choose(int row);
    const Program* chosen() const;
    bool canEnd() const;
    bool forces() const; // it was asked and is still there, or can't be asked

    bool asked() const { return !m_chosen.empty() && m_chosen == m_asked; }

    const std::string& trouble() const { return m_trouble; }

    bool end(Programs& programs);                // the chosen one
    std::string nothing() const;                 // what to say when there is no row
    static std::string size(std::int64_t bytes); // "1.4 MB", "-" when it is not known

private:
    std::vector<Program> m_all;
    bool m_known = false;
    bool m_failed = false;
    // m_chosen and m_asked: an id
    std::string m_sought;
    std::string m_chosen;
    std::string m_asked;
    std::string m_trouble;
};

} // namespace updraft::legacy
