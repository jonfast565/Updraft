// +--------------------------------------------------------------------------------------------------+
// | File:        StatusWords.h                                                                       |
// | Description: How each product stands, in words for the window.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Offer.h"
#include "OfferFinder.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/legacy/ProductStatus.h"

#include <string>
#include <vector>

namespace updraft::legacy
{

// How each product stands, in words for the window.
class StatusWords
{
public:
    StatusWords(Common& common, OfferFinder& offerFinder);

    std::vector<ProductStatus> status() const;
    static std::string headline(const std::vector<ProductStatus>& all); // all of it in one sentence

private:
    ProductStatus statusOf(const Product& product) const;
    void describe(ProductStatus& status, const Product& product, const ProductState& state, const Offer& offer) const;
    void describeOffer(ProductStatus& status, const Product& product, const ProductState& state,
                       const Offer& offer) const;
    static void tell(ProductStatus* status, ProductStatus::Kind kind, std::string state, std::string message,
                     std::string advice = {});

    Common& m_common;
    OfferFinder& m_offerFinder;
};

} // namespace updraft::legacy
