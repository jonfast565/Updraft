// +--------------------------------------------------------------------------------------------------+
// | File:        SoftwareDesk.h                                                                      |
// | Description: The software of this machine: what it has, what the catalogue offers it, what       |
// |              people and the fleet want of that.                                                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"

#include <memory>

namespace updraft::agent
{

class ProductList;
class OwnWindow;
class SoftwareChoices;
class SystemSoftware;
class SoftwareOffers;
class SoftwarePortal;
class AssignedKeeper;
struct SoftwareContext;

// The software of this machine: what it has, what the catalogue offers it, what people and the fleet want of that. One
// class for each part; this puts them together.
class UPDRAFT_AGENT_EXPORT SoftwareDesk
{
public:
    explicit SoftwareDesk(SoftwareContext context);
    ~SoftwareDesk();
    SoftwareDesk(const SoftwareDesk&) = delete;
    SoftwareDesk& operator=(const SoftwareDesk&) = delete;

    void refresh(); // after a look at the catalogue
    void changed(); // for windows and the fleet

    ProductList& products() const { return *m_products; }

    OwnWindow& window() const { return *m_window; }

    SoftwareChoices& choices() const { return *m_choices; }

    SystemSoftware& system() const { return *m_system; }

    SoftwareOffers& offers() const { return *m_offers; }

    SoftwarePortal& portal() const { return *m_portal; }

    AssignedKeeper& assigned() const { return *m_assigned; }

private:
    std::unique_ptr<SoftwareContext> m_context;
    std::unique_ptr<ProductList> m_products;
    std::unique_ptr<OwnWindow> m_window;
    std::unique_ptr<SoftwareChoices> m_choices;
    std::unique_ptr<SystemSoftware> m_system;
    std::unique_ptr<SoftwareOffers> m_offers;
    std::unique_ptr<SoftwarePortal> m_portal;
    std::unique_ptr<AssignedKeeper> m_assigned;
};

} // namespace updraft::agent
