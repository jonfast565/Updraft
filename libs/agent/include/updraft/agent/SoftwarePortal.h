// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwarePortal.h                                                                    |
// | Description: The software portal: what the catalogue offers this machine, and what a person at   |
// |              it does with each package.                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/base/Json.h"
#include "updraft/model/Catalog.h"

#include <cstddef>
#include <string>
#include <vector>

namespace updraft::agent
{

struct SoftwareContext;
class ProductList;
class SoftwareChoices;
class SystemSoftware;

// The software portal: what the catalogue offers this machine, and what a person at it does with each package. Every
// "why not" is a short code; "" = it is done or under way.
class UPDRAFT_AGENT_EXPORT SoftwarePortal
{
public:
    SoftwarePortal(const SoftwareContext& context, ProductList& products, SoftwareChoices& choices,
                   SystemSoftware& system, SoftwareOffers& offers)
        : m_context(context),
          m_products(products),
          m_choices(choices),
          m_system(system),
          m_offers(offers)
    {}

    base::Json list(std::size_t offset) const;       // the packages from there on, as many as fit one answer
    base::Json package(const std::string& id) const; // everything about one; empty when it is not shown here
    // The picture of a package, by the SHA-256 its summary names: {icon, png (base64)}, {icon, coming} until the event
    // softwareIcon {icon, ok}, or {icon} when it can't be had. Empty: the catalogue names no such picture.
    base::Json icon(const std::string& icon);
    std::string install(const std::string& id);
    std::string remove(const std::string& id);
    std::string request(const std::string& id, const std::string& note);
    // Takes a product off this machine: "" when it is under way, else why not. `command`: the signed one that asked,
    // whose result then follows for a system package (*later).
    std::string uninstall(const std::string& product, const std::string& command, bool* later);

private:
    static base::Json textList(const std::vector<std::string>& v);
    static base::Json categoriesOf(const Catalog& c);
    static base::Json collectionsOf(const Catalog& c);

    std::vector<std::string> shown(const SoftwareOffers::Here& machine) const;
    void addShown(const Catalog& catalog, const SoftwareOffers::Here& machine, std::vector<std::string>* ids) const;
    base::Json summary(const std::string& id, const SoftwareOffers::Here& here) const;

    const SoftwareContext& m_context;
    ProductList& m_products;
    SoftwareChoices& m_choices;
    SystemSoftware& m_system;
    SoftwareOffers& m_offers;
};

} // namespace updraft::agent
