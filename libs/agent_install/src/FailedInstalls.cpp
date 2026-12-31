#include "updraft/agent_install/FailedInstalls.h"

namespace updraft::agent
{

void FailedInstalls::retryWithNewTrust(const std::string& product, std::int64_t trust)
{
    const auto it = m_unvouched.find(product);
    if (it != m_unvouched.end() && it->second != trust)
    {
        m_unvouched.erase(it);
        m_failed.erase(product);
    }
}

} // namespace updraft::agent
