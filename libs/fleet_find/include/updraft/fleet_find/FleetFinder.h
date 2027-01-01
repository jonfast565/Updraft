// +--------------------------------------------------------------------------------------------------+
// | File:        FleetFinder.h                                                                       |
// | Description: Finds fleet servers for a person's program.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/discover/FoundPlace.h"
#include "updraft/discover_net/Seeker.h"
#include "updraft/fleet_find/Export.h"
#include "updraft/keys/KnownFleet.h"

#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace updraft::fleet_find
{

// Finds fleet servers for a person's program. A server of the fleet this computer works for proves itself; all others
// are only listed, as what somebody on the network says. Where a server was found is kept once it worked, and from then
// on everything for its address goes there. Any thread; looking waits for seconds.
class UPDRAFT_FLEET_FIND_EXPORT FleetFinder
{
public:
    struct Found
    {
        std::string name; // the fleet's, as it says itself
        std::string url;
        std::string fleet;   // the fingerprint of its root, as it says itself
        bool proven = false; // it is one of the servers of this computer's fleet
    };

    FleetFinder(std::string file, keys::KnownFleet& known, discover::Seeker::Ask ask = discover::Seeker::askAll);

    static std::string systemFile();

    void restore(); // goes where servers were found before; fast, once at the start

    std::vector<Found> look(const discover::Seeker::Stop& stop = {}); // all on this network, the proven ones first
    // The server with this address may be somewhere else by now: if one of the fleet is found, everything for the
    // address goes there. False: none was.
    bool seek(const std::string& server, const discover::Seeker::Stop& stop = {});
    void worked(const std::string& server);               // it answered: that is kept
    std::string placeOf(const std::string& server) const; // where it goes now, "" = where its address says

private:
    static std::string fresh();

    std::optional<discover::Answer> ours(const discover::Seeker::Stop& stop); // a server of the known fleet
    bool proves(const discover::Answer& answer); // gets the fleet's trust file from it when that is missing or old
    bool go(const std::string& origin, const discover::FoundPlace& place);
    void save() const;

    std::string m_file;
    keys::KnownFleet& m_known;
    discover::Seeker::Ask m_ask;
    mutable std::mutex m_lock;
    std::map<std::string, discover::FoundPlace> m_kept; // by the origin each stands in for
    std::map<std::string, discover::FoundPlace> m_now;
};

} // namespace updraft::fleet_find
