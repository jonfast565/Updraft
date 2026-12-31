// +--------------------------------------------------------------------------------------------------+
// | File:        FileChanges.h                                                                       |
// | Description: Changes files and folders for a setup script, silently: each change is one record   |
// |              in the journal, then the change.                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "../Installed.h"
#include "../Journal.h"
#include "ScriptState.h"
#include "updraft/legacy/Progress.h"

#include <cstdint>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::legacy
{

// Changes files and folders for a setup script, silently: each change is one record in the journal, then the change. It
// keeps the list of what is installed, and tells the installer's window.
class FileChanges
{
public:
    struct Place
    {
        std::string from;
        std::string to;
        int mode = -1;
        bool payload = false;
        std::string sha256;
        std::int64_t size = 0;
    };

    // work: a private folder, as the system writes it. bytes: how much is in the package.
    FileChanges(Ground& ground, Journal& journal, const ScriptState& state, std::string work, std::int64_t bytes);
    FileChanges(const FileChanges&) = delete;
    FileChanges& operator=(const FileChanges&) = delete;

    const std::set<Installed>& installed() const { return m_installed; }

    std::string put(const std::vector<Place>& files); // "" or why not, as the others that return a text
    std::string folder(const std::string& path);
    std::string store(const std::string& path, const std::string& bytes);        // a whole file
    bool remove(const std::vector<std::string>& paths, std::string* why);        // files and links
    bool removeFolders(const std::vector<std::string>& paths, std::string* why); // those that are empty
    bool makeRoom(const std::string& path, std::string* why);     // for a new file: what is there goes into the journal
    void renamed(const std::string& from, const std::string& to); // what is installed is there now
    std::optional<std::string> text(const std::string& path, std::string* why) const; // "" for one that is not there
    std::string tree(const std::string& at, std::vector<std::string>* folders, std::vector<std::string>* files) const;

    bool isFile(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::File; }

    bool isFolder(const std::string& p) const { return m_ground.kind(p) == Ground::Kind::Folder; }

    void note(const std::string& kind, const std::string& target, const std::string& meta = {})
    {
        m_installed.insert({ kind, target, meta });
        log(kind == "file"   ? "Copied"
            : kind == "dir"  ? "Folder"
            : kind == "link" ? "Shortcut"
                             : "Registry",
            kind, target, meta);
    }

    // For the log of an installer: "Copied C:\Updraft\Updraft.exe".
    void log(const char* what, const std::string& kind, const std::string& target, const std::string& meta) const;

    void goes() { m_goes = true; } // the package is taken away: the bars are those of an uninstaller

private:
    void tell(const Place& place, std::int64_t bytes) const; // how much of this file is written

    std::vector<std::string> newFolders(const std::string& folder) const;
    void takesAway(const std::string& path, base::Json::Array* undo, std::map<std::string, std::string>* backups);
    void planFolders(const std::string& folder, base::Json::Array* undo, std::set<std::string>* folders) const;
    std::string plan(const std::vector<Place>& files, base::Json::Array* undo,
                     std::map<std::string, std::string>* backups, std::set<std::string>* folders);
    std::string putOne(const Place& place, const std::string& own, std::map<std::string, std::string>* backups);
    void removed(const std::string& path, int done, int all) const;

    Ground& m_ground;
    Journal& m_journal;
    const ScriptState& m_state;
    std::string m_work;
    std::set<Installed> m_installed;
    Progress m_progress;
    bool m_goes = false;
};

} // namespace updraft::legacy
