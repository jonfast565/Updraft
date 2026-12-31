// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareRemoval.h                                                                   |
// | Description: Removes software, and tells the fleet server.                                       |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "Installs.h"
#include "OfferFinder.h"
#include "updraft/base/Version.h"
#include "updraft/legacy/Product.h"
#include "updraft/legacy/ProductState.h"
#include "updraft/legacy/State.h"
#include "updraft/model/InstallerSpec.h"

#include <optional>
#include <string>

namespace updraft::legacy
{

// Removes software, and tells the fleet server.
class SoftwareRemoval
{
public:
    SoftwareRemoval(Common& common, OfferFinder& offerFinder, Installs& installs);

    std::string removalRefusal(const std::string& id, const ProductState& p) const;
    bool takeAway(const std::string& id, std::string* why);
    void settleRemoval(const Product& product, const std::string& trouble);
    void delist(const std::string& id);

private:
    static std::optional<InstallerSpec> installerOf(const ProductState& p);
    bool removed(const Product& product, std::string* why);
    bool notRemoved(const Product& product, const std::string& message, std::string* why);
    void tellRemoval(const Product& product, const base::Version& version, bool ok, State* next) const;

    Common& m_common;
    OfferFinder& m_offerFinder;
    Installs& m_installs;
};

} // namespace updraft::legacy
