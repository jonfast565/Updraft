#include "PolicyView.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Sha256.h"
#include "updraft/model/Policy.h"
#include "updraft/rollout/VersionChange.h"

namespace updraft::publish
{

PolicyView::PolicyView(const Policy& policy, const rollout::VersionChange& v)
    : m_product(policy.product(v.product)),
      m_want(*base::Version::parse(v.version)),
      m_package(policy.packages.count(v.product) > 0)
{
    if (!m_product)
    {
        return;
    }

    const auto it = m_product->channels.find(v.channel);
    if (it != m_product->channels.end())
    {
        m_channel = &it->second;
    }
}

const base::Version* PolicyView::pin(const std::string& group) const
{
    if (!m_product)
    {
        return nullptr;
    }

    const auto it = m_product->pins.find("host-group:" + group);

    return it == m_product->pins.end() ? nullptr : &it->second;
}

} // namespace updraft::publish
