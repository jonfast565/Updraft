// +--------------------------------------------------------------------------------------------------+
// | File:        OwnDebs.h                                                                           |
// | Description: Which of the agent's own .deb packages in the cache are the ones it installed: the  |
// |              way back of its next update.                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/state/StateDb.h"

#include <string>

namespace updraft::agent
{

// Which of the agent's own .deb packages in the cache are the ones it installed: the way back of its next update.
class UPDRAFT_AGENT_INSTALL_EXPORT OwnDebs
{
public:
    explicit OwnDebs(StateDb& db)
        : m_db(db)
    {}

    bool isHere(const std::string& version, const std::string& file) const; // that package, and not changed since
    void note(const std::string& version, const std::string& sha256,
              const std::string& other) const; // and keep `other`

private:
    StateDb& m_db;
};

} // namespace updraft::agent
