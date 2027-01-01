#include "OwnProduct.h"

#include "updraft/legacy/Catalogue.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/model/Grant.h"

#include <algorithm>

namespace updraft::legacy
{

bool OwnProduct::named(const Product& product)
{
    return !product.own && (product.self || product.name == kId);
}

bool OwnProduct::wanted() const
{
    const auto& products = m_common.config.products;
    const auto grant = m_common.catalogue ? m_common.catalogue->grant(kId) : std::nullopt;

    return m_common.config.selfUpdate && grant && grant->kind == Grant::Kind::Release && m_change.possible() &&
           std::none_of(products.begin(), products.end(), named);
}

void OwnProduct::refresh()
{
    auto& products = m_common.config.products;

    const auto isOwn = [](const Product& p)
    {
        return p.own;
    };

    const auto there = std::find_if(products.begin(), products.end(), isOwn);

    if (wanted() == (there != products.end()))
    {
        return;
    }

    if (there != products.end())
    {
        products.erase(there);
        m_common.offers.erase(kId);
        return;
    }

    Product product;
    product.name = kId;
    product.self = product.own = true;
    product.automatic = !m_common.config.asks; // elsewhere "ask" is what counts unsaid; the agent installs its own

    if (const auto known = m_common.state.products.find(kId);
        known != m_common.state.products.end() && !known->second.channel.empty())
    {
        product.channel = known->second.channel;
    }

    products.push_back(product);

    if (!m_common.takesOver)
    {
        m_record.settleSelf(product);
    }
}

} // namespace updraft::legacy
