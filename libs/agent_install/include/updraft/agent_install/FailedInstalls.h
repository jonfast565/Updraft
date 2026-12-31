// +--------------------------------------------------------------------------------------------------+
// | File:        FailedInstalls.h                                                                    |
// | Description: Which version of a product failed, so that no check puts it there again by itself.  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"

#include <cstdint>
#include <map>
#include <string>

namespace updraft::agent
{

// Which version of a product failed, so that no check puts it there again by itself.
class UPDRAFT_AGENT_INSTALL_EXPORT FailedInstalls
{
public:
    void note(const std::string& product, const std::string& version) { m_failed[product] = version; }

    void forget(const std::string& product) { m_failed.erase(product); }

    // The trust file of that number vouched for nobody who approved it.
    void unvouched(const std::string& product, std::int64_t trust) { m_unvouched[product] = trust; }

    void vouched(const std::string& product) { m_unvouched.erase(product); }

    void retryWithNewTrust(const std::string& product, std::int64_t trust); // forgets it when that has changed since

    const std::map<std::string, std::string>& all() const { return m_failed; }

private:
    std::map<std::string, std::string> m_failed; // product -> version
    std::map<std::string, std::int64_t> m_unvouched;
};

} // namespace updraft::agent
