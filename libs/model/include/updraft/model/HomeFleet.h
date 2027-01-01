// +--------------------------------------------------------------------------------------------------+
// | File:        HomeFleet.h                                                                         |
// | Description: Where Updraft itself comes from: the repository with its releases, and the root     |
// |              whose fleet approves them.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/Export.h"

#include <string>
#include <string_view>

namespace updraft
{

// Where Updraft itself comes from: the repository with its releases, and the root whose fleet approves them. A machine
// that belongs to no fleet goes by it, so that Updraft keeps itself up to date. A build without a root offers nothing.
class UPDRAFT_MODEL_EXPORT HomeFleet
{
public:
    struct Place
    {
        std::string repository; // owner/repo
        std::string branch;
        std::string root; // as in agent.json: the certificate in base64, on one line
    };

    explicit HomeFleet(Place place)
        : m_place(std::move(place))
    {}

    static HomeFleet builtIn(); // cmake/UpdraftHome.cmake

    const Place& place() const { return m_place; }

    bool there() const;

    // Whether a machine with this repository and root goes by it.
    bool is(std::string_view repository, std::string_view root) const;
    bool isIn(const base::Json& config) const; // agent.json
    // The first agent.json of a machine without a fleet; `token` only while the repository is private.
    base::Json config(bool person, const std::string& token) const;
    base::Json oldConfig() const; // the same for the clients of old systems: config.jsn
    // agent.json without all that is this fleet's, for a machine that joins another one.
    static base::Json without(const base::Json& config);

private:
    Place m_place;
};

} // namespace updraft
