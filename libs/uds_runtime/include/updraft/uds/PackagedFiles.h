// +--------------------------------------------------------------------------------------------------+
// | File:        PackagedFiles.h                                                                     |
// | Description: Says which files belong to the system's package manager (dpkg, rpm, Haiku's         |
// |              packages), so that Updraft leaves them alone: that one expects to be the only one   |
// |              who changes them.                                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/uds_runtime/Export.h"

#include <functional>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <vector>

namespace updraft::uds
{

// Says which files belong to the system's package manager (dpkg, rpm, Haiku's packages), so that Updraft leaves them
// alone: that one expects to be the only one who changes them. An answer it can't get counts as "belongs to one".
// It remembers what it asked, so one is made for each piece of work.
class UPDRAFT_UDS_RUNTIME_EXPORT PackagedFiles
{
public:
    enum class Change
    {
        Edit,  // new content or rights: a package manager keeps an administrator's changes to configuration files
        Remove // deleted or moved away
    };

    // Where this system keeps its tools and what they know. Tests have their own.
    struct Where
    {
        std::vector<std::string> tools = { "/usr/bin", "/bin", "/usr/sbin", "/sbin" }; // only root writes there
        std::string dpkg = "/var/lib/dpkg/status";
        std::vector<std::string> rpm = { "/usr/lib/sysimage/rpm", "/var/lib/rpm" };
        std::string haikuHome = "/boot/home";
    };

    static PackagedFiles ofThisSystem();

    static PackagedFiles none() { return { "", {} }; } // for a sandbox: nothing there is a package's

    PackagedFiles(std::string os, Where where);

    // The package this file has to be left to: "" when that can't be told by name, nothing when the change is fine.
    std::optional<std::string> keeper(const std::string& path, Change change);
    // Why this may not be done to a file; "" when it may.
    std::string refusal(const std::string& path, Change change);
    // The same for a folder with everything in it.
    std::string folderRefusal(const std::string& path);

    // The packages of each path in the answer of dpkg-query -S; nothing when a line isn't understood.
    static std::optional<std::map<std::string, std::string>> readDpkg(const std::string& output);
    // The first package in the answer of rpm -qf, "" when every line says that there is none.
    static std::optional<std::string> readRpm(const std::string& output);
    static std::set<std::string> readConffiles(const std::string& output);
    static std::set<std::string> readRpmConfig(const std::string& output);
    static std::string escaped(const std::string& path); // so that dpkg takes it as it is, not as a pattern

private:
    struct Owner
    {
        bool known = true;
        std::string package; // "" = none
        bool byRpm = false;
    };

    static std::string words(const std::string& path, const std::string& package);
    static std::string real(const std::string& path);
    static std::vector<std::string> spellings(const std::string& real);
    static bool under(const std::string& path, const std::string& folder);

    Owner ownerOf(const std::string& real);
    Owner dpkgOwner(const std::string& real);
    Owner rpmOwner(const std::vector<std::string>& paths) const;
    bool isFree(const std::string& real) const;
    bool isConfig(const std::string& real, const Owner& owner);
    std::string haikuRefusal(const std::string& path, bool withContent) const;
    std::optional<std::map<std::string, std::string>> askDpkg(const std::vector<std::string>& paths) const;
    std::optional<std::string> run(const std::string& program, const std::vector<std::string>& args,
                                   int mostExit) const;
    std::string tool(const std::string& name) const;

    Where m_where;
    bool m_haiku = false;
    std::string m_dpkg; // the tool, "" when this system isn't dpkg's
    std::string m_rpm;
    std::set<std::string> m_free;                          // folders without any package's file in them
    std::map<std::string, std::string> m_owners;           // path -> package, "" = none
    std::set<std::string> m_listed;                        // folders whose files are all in m_owners
    std::map<std::string, std::set<std::string>> m_config; // package -> its configuration files
};

} // namespace updraft::uds
