// +--------------------------------------------------------------------------------------------------+
// | File:        AssignedKeeper.h                                                                    |
// | Description: Puts on this machine what the fleet assigned to it (AssignedSoftware): installs     |
// |              what is missing, a few times at most, and tells the fleet what is here.             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/model/AssignedRecord.h"
#include "updraft/model/AssignedSoftware.h"

#include <string>

namespace updraft::agent
{

struct SoftwareContext;
class ProductList;
class SoftwareChoices;
class SystemSoftware;

// Puts on this machine what the fleet assigned to it (AssignedSoftware): installs what is missing, a few times at most,
// and tells the fleet what is here.
class AssignedKeeper
{
public:
    AssignedKeeper(const SoftwareContext& context, ProductList& products, SoftwareChoices& choices,
                   SystemSoftware& system, SoftwareOffers& offers)
        : m_context(context),
          m_products(products),
          m_choices(choices),
          m_system(system),
          m_offers(offers)
    {}

    void follow();
    void report(); // what was chosen here and what is missing, when that changed and once a day

private:
    void keep(const std::string& id); // it is here: from now on it is the fleet's choice
    void put(const std::string& id, const SoftwareOffers::Offer& offer);
    std::string why(const std::string& id, const AssignedSoftware::Item& item,
                    const SoftwareOffers::Here& here) const; // why it isn't here, "" = it is on its way
    AssignedRecord record() const;

    const SoftwareContext& m_context;
    ProductList& m_products;
    SoftwareChoices& m_choices;
    SystemSoftware& m_system;
    SoftwareOffers& m_offers;
};

} // namespace updraft::agent
