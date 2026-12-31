// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareOffers.h                                                                    |
// | Description: What may be done with each package of the catalogue on this machine, and why not.   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/model/Catalog.h"
#include "updraft/model/Grant.h"
#include "updraft/model/Policy.h"
#include "updraft/model/SoftwareOffer.h"
#include "updraft/package/Package.h"

#include <optional>
#include <string>

namespace updraft::agent
{

struct SoftwareContext;
class ProductList;
class SystemSoftware;

// What may be done with each package of the catalogue on this machine, and why not. SoftwareOffer decides; this finds
// out what it goes by.
class SoftwareOffers
{
public:
    SoftwareOffers(const SoftwareContext& context, ProductList& products, SystemSoftware& system)
        : m_context(context),
          m_products(products),
          m_system(system)
    {}

    // Every "why not" is a short code; "" = it may be done now.
    struct Offer
    {
        std::string id;
        std::string state;   // available | installed | update | working | waiting | unavailable | withdrawn
        bool system = false; // a package of the operating system's package manager
        std::string installed;
        std::string version; // what would be here
        std::string install;
        std::string remove;
        std::string request;
        std::string assign; // why the fleet can't put it here
    };

    // looked up once for all packages
    struct Here
    {
        std::optional<Policy> policy; // none: nothing new may be installed now
        std::string manager;          // the system's package manager, "" = none is used
    };

    static constexpr const char* kAsked = "portal.asked"; // package -> when somebody here asked for it

    Here here() const;
    Offer offer(const std::string& id, const Here& here) const;
    bool askedLately(const std::string& id) const;

    std::string removeRefusal(const std::string& id, bool person) const
    {
        return SoftwareOffer(facts(id)).remove(person);
    }

private:
    std::string target(const Catalog::Package& package, const Grant& grant, const Here& here,
                       std::string* version) const;
    SoftwareOffer::Facts facts(const std::string& id) const; // as much of them as removing it asks for

    const SoftwareContext& m_context;
    ProductList& m_products;
    SystemSoftware& m_system;
};

} // namespace updraft::agent
