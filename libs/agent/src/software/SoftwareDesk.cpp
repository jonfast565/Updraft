#include "updraft/agent/SoftwareDesk.h"

#include "AssignedKeeper.h"
#include "OwnWindow.h"
#include "ProductList.h"
#include "SoftwareChoices.h"
#include "SoftwareContext.h"
#include "SystemSoftware.h"
#include "updraft/agent/SoftwareOffers.h"
#include "updraft/agent/SoftwarePortal.h"

namespace updraft::agent
{

SoftwareDesk::SoftwareDesk(SoftwareContext context)
    : m_context(std::make_unique<SoftwareContext>(std::move(context))),
      m_products(std::make_unique<ProductList>(*m_context)),
      m_window(std::make_unique<OwnWindow>(*m_context)),
      m_choices(std::make_unique<SoftwareChoices>(*m_context, *m_products)),
      m_system(std::make_unique<SystemSoftware>(*m_context, *m_products, *m_choices)),
      m_offers(std::make_unique<SoftwareOffers>(*m_context, *m_products, *m_system)),
      m_portal(std::make_unique<SoftwarePortal>(*m_context, *m_products, *m_choices, *m_system, *m_offers)),
      m_assigned(std::make_unique<AssignedKeeper>(*m_context, *m_products, *m_choices, *m_system, *m_offers))
{
    m_context->changed = [this]
    {
        changed();
    };
}

SoftwareDesk::~SoftwareDesk() = default;

void SoftwareDesk::refresh()
{
    m_choices->refresh();
    m_products->refresh();
    changed();
}

void SoftwareDesk::changed()
{
    m_context->voice.event("softwareChanged", base::Json(base::Json::Object{}));
    m_assigned->report();
}

} // namespace updraft::agent
