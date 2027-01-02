// +--------------------------------------------------------------------------------------------------+
// | File:        GitHubApp.h                                                                         |
// | Description: The GitHub App a person made for their organization, as this machine has it: its    |
// |              client ID and its private key.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Time.h"
#include "updraft/build_pool/Export.h"

#include <string>
#include <string_view>

namespace updraft::build_pool
{

// The GitHub App a person made for their organization, as this machine has it: its client ID and its private key. The
// key is a secret: it signs tokens here and goes nowhere.
class UPDRAFT_BUILD_POOL_EXPORT GitHubApp
{
public:
    GitHubApp() = default;

    GitHubApp(std::string id, std::string key)
        : m_id(std::move(id)),
          m_key(std::move(key))
    {}

    bool isSet() const { return !m_id.empty() && !m_key.empty(); }

    static bool validId(std::string_view id);            // a client ID, or the older number
    static std::string keyProblem(std::string_view pem); // "" = an RSA key without a password, as GitHub hands it out
    std::string token(base::TimePoint now) const;        // signed (RS256), good for some minutes; "" = no good key

private:
    std::string m_id;
    std::string m_key;
};

} // namespace updraft::build_pool
