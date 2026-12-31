// +--------------------------------------------------------------------------------------------------+
// | File:        Reports.h                                                                           |
// | Description: What the fleet server is told of this computer.                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "ChosenSoftware.h"
#include "Common.h"
#include "Offer.h"
#include "OfferFinder.h"
#include "OwnComputer.h"
#include "updraft/base/Json.h"
#include "updraft/legacy/Product.h"

#include <string>

namespace updraft::legacy
{

// What the fleet server is told of this computer. No names of people or files but with report.details, and the
// computer's own only with report.identify.
class Reports
{
public:
    Reports(Common& common, OfferFinder& offerFinder, ChosenSoftware& chosenSoftware, OwnComputer& ownComputer);

    base::Json about() const; // this computer, for its fleet server

private:
    base::Json trustReport() const;
    base::Json productsReport() const;
    base::Json stateReport(base::Json products, const base::Json& groups) const;
    base::Json telemetryReport(const base::Json& groups) const;
    base::Json softwareReport() const;
    std::string readyReason(const Product& product, const Offer& offer) const;

    Common& m_common;
    OfferFinder& m_offerFinder;
    ChosenSoftware& m_chosenSoftware;
    OwnComputer& m_ownComputer;
};

} // namespace updraft::legacy
