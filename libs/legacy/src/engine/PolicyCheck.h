// +--------------------------------------------------------------------------------------------------+
// | File:        PolicyCheck.h                                                                       |
// | Description: Reads the trust file and the policy, and what the policy offers.                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "Common.h"
#include "OfferFinder.h"
#include "OwnProduct.h"
#include "updraft/model/Policy.h"

#include <string>

namespace updraft::legacy
{

// Reads the trust file and the policy, and what the policy offers. Runs nothing.
class PolicyCheck
{
public:
    PolicyCheck(Common& common, OfferFinder& offerFinder, OwnProduct& ownProduct);

    bool check(std::string* why); // read the policy and what it offers; runs nothing
    std::string followTrust();    // a newer trust.json, when there is one: "" or why it was not used

private:
    std::string acceptPolicy(const Policy& policy, const std::string& sha256,
                             const std::string& signer); // "" = accepted and remembered
    bool awaitsFirstPolicy(const std::string& why) const;

    Common& m_common;
    OfferFinder& m_offerFinder;
    OwnProduct& m_ownProduct;
};

} // namespace updraft::legacy
