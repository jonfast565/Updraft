// +--------------------------------------------------------------------------------------------------+
// | File:        Fetcher.h                                                                           |
// | Description: Fetches a package into the work folder, checked against its manifest.               |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Offer.h"
#include "OfferFinder.h"
#include "updraft/legacy/Product.h"

#include <string>

namespace updraft::legacy
{

// Fetches a package into the work folder, checked against its manifest.
class Fetcher
{
public:
    Fetcher(Common& common, OfferFinder& offerFinder);

    std::string fetch(const Product& product, const Offer& offer,
                      std::string* file) const; // "" = a verified private copy is at *file

private:
    Common& m_common;
    OfferFinder& m_offerFinder;
};

} // namespace updraft::legacy
