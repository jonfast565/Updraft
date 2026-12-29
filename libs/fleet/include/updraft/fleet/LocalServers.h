// +--------------------------------------------------------------------------------------------------+
// | File:        LocalServers.h                                                                      |
// | Description: The fleet servers that run on this computer.                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-29                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/Export.h"

#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet
{

// The fleet servers that run on this computer. Each notes its address while it listens, in a folder that only its owner
// or an administrator can write; the console reads them, so that nobody types an address the computer knows.
class UPDRAFT_FLEET_EXPORT LocalServers
{
public:
    struct Places
    {
        std::string own;                 // where a server that runs as this user puts its note
        std::vector<std::string> others; // looked through as well
        bool isShared = false;           // `own` is the computer's: everybody may read it
    };

    explicit LocalServers(Places places);
    static LocalServers system();

    // The address people on this computer use for a server that listens on `bind`; "" when there is none that can be
    // told. `name`: the one in its certificate, "" for plain HTTP.
    static std::string address(const std::string& bind, int port, const std::string& name);

    std::string note(const std::string& url) const; // of this process; "" or why not
    void forget() const;
    std::vector<std::string> running() const; // addresses, the newest server first

private:
    struct Note
    {
        std::string url;
        std::string since;
    };

    static std::optional<Note> read(const std::string& file); // only of a server that is still there
    static std::vector<std::string> files(const std::string& folder);
    std::string ownFile() const;
    std::string prepare() const;

    Places m_places;
};

} // namespace updraft::fleet
