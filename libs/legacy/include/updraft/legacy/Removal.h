// +--------------------------------------------------------------------------------------------------+
// | File:        Removal.h                                                                           |
// | Description: Takes away what an Installation put here, and what the client added since.          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/InstallerSystem.h"
#include "updraft/legacy/Setup.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// Takes away what an Installation put here, and what the client added since. Settings and history stay unless the
// person says otherwise.
class UPDRAFT_LEGACY_EXPORT Removal
{
public:
    enum class Page
    {
        Ask,
        Removing,
        Finished
    };

    Removal(Host& host, InstallerSystem& system, std::string folder);

    Page page() const { return m_page; }

    std::string title() const;
    std::string text() const;
    std::string whyNot() const; // "" = it can be removed

    static const char* allLabel() { return "Remove &settings and history, too"; }

    bool all() const { return m_all; }

    void setAll(bool all) { m_all = all; }

    void goOn(); // from Ask to Removing, where the window calls remove()
    void remove();

    const std::string& trouble() const { return m_trouble; }

    bool worked() const { return m_page == Page::Finished && m_trouble.empty(); }

    bool restart() const { return m_restart; }

private:
    std::vector<Setup::Order> orders() const;
    std::string work();

    Host& m_host;
    InstallerSystem& m_system;
    std::string m_folder;
    std::string m_trouble;
    Page m_page = Page::Ask;
    bool m_all = false;
    bool m_restart = false;
};

} // namespace updraft::legacy
