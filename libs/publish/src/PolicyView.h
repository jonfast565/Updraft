// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyView.h                                                                        |
// | Description: What the policy says today about the plan's product and channel.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/ChannelTarget.h"
#include "updraft/model/Policy.h"
#include "updraft/model/ProductPolicy.h"
#include "updraft/rollout/VersionChange.h"

#include <algorithm>

namespace updraft::publish
{

// What the policy says today about the plan's product and channel.
class PolicyView
{
public:
    PolicyView(const Policy& policy, const rollout::VersionChange& v);

    bool package() const { return m_package; }

    bool recalled() const { return m_product && m_product->isRecalled(m_want); }

    const ChannelTarget* channel() const { return m_channel; }

    bool targets() const { return m_channel && m_channel->version == m_want; }

    const base::Version* pin(const std::string& group) const;

    bool pinnedElsewhere(const std::string& group) const
    {
        const base::Version* version = pin(group);

        return version && *version != m_want;
    }

    bool overridden(const std::string& channel) const
    {
        const auto matches = [&](const auto& o)
        {
            return o.second.count(channel) > 0;
        };

        return m_product && std::ranges::any_of(m_product->platformOverrides, matches);
    }

private:
    const ProductPolicy* m_product;
    const ChannelTarget* m_channel = nullptr;
    base::Version m_want;
    bool m_package;
};

} // namespace updraft::publish
