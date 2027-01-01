// +--------------------------------------------------------------------------------------------------+
// | File:        Installation.h                                                                      |
// | Description: An installer of the client for old systems, page by page: what each says, what may  |
// |              be done there and why not.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/legacy/Export.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/InstallerBox.h"
#include "updraft/legacy/InstallerSystem.h"
#include "updraft/legacy/JoinFile.h"
#include "updraft/legacy/Setup.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// An installer of the client for old systems, page by page: what each says, what may be done there and why not. Its
// window only draws it. All of an install or none of it; a client that is there is updated in its place.
class UPDRAFT_LEGACY_EXPORT Installation
{
public:
    // Its record is apart from the client's own, which a later update of the client by itself replaces.
    static constexpr const char* kProduct = "updraft-setup";
    static constexpr const char* kHome = "github.com";
    static constexpr const char* kStarts = "SEC_START"; // how the ids of sections for a check at every start begin

    enum class Page
    {
        Welcome,
        Folder,
        Options,
        Ready,
        Installing,
        Finished
    };

    // `file`: the installer itself, with the packages in it.
    Installation(Host& host, InstallerSystem& system, const std::string& file);

    Page page() const { return m_page; }

    std::string title() const;
    std::string text() const;
    std::string nextLabel() const;
    std::string whyNot() const; // "" = it goes on from here

    bool mayGoOn() const { return m_page != Page::Installing && whyNot().empty(); }

    bool mayGoBack() const;

    bool mayCancel() const { return m_page < Page::Installing; }

    void goOn(); // from Ready to Installing, where the window calls install()
    void goBack();

    const std::string& folder() const { return m_folder; }

    void setFolder(const std::string& folder);

    std::string startLabel() const { return m_system.startLabel(); }

    std::string noStart() const { return m_system.noStart(); }

    bool starts() const { return m_starts && noStart().empty(); }

    void setStarts(bool starts) { m_starts = starts; }

    bool joins() const { return m_joins; }

    void setJoins(bool joins) { m_joins = joins; }

    const std::string& fleetFile() const { return m_fleetFile; }

    void setFleetFile(const std::string& file);
    std::string fleetText() const; // below its field: the problem with it, or what to compare
    bool fleetIsWrong() const;

    bool updates() const { return !m_before.empty(); } // a client is there already

    const std::string& version() const { return m_box.version(); }

    void install(); // to Finished, however it goes

    const std::string& trouble() const { return m_trouble; }

    const std::string& logFile() const { return m_logFile; } // "" = there is none

    bool worked() const { return m_page == Page::Finished && m_trouble.empty(); }

    bool restart() const { return m_restart; }

private:
    void look();
    std::string beforeProblem() const;
    std::string strangers() const;
    std::string readyText() const;
    std::string finishedText() const;
    std::string work(bool fresh);
    std::string putIn();
    std::string arrange();
    void putBack(bool fresh);
    std::string packageFile() const;
    void beginLog();
    void endLog();

    Host& m_host;
    InstallerSystem& m_system;
    InstallerBox m_box;
    std::string m_damage; // why the installer itself can't be used
    std::string m_folder;
    std::string m_before; // the version that is there
    std::string m_fleetFile;
    JoinFile m_fleet;
    std::string m_fleetSha;
    std::string m_trouble;
    std::string m_logFile;
    Page m_page = Page::Welcome;
    bool m_starts = true;
    bool m_joins = false;
    bool m_restart = false;
};

} // namespace updraft::legacy
