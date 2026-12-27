// +--------------------------------------------------------------------------------------------------+
// | File:        ServicePart.h                                                                       |
// | Description: Keeps whether a service starts and runs as the fleet set it, and can restore how it |
// |              was.                                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/agent/SystemServices.h"
#include "updraft/base/Json.h"
#include "updraft/model/SystemItem.h"
#include "updraft/model/SystemPart.h"

#include <memory>

namespace updraft::agent
{

class UPDRAFT_AGENT_EXPORT ServicePart : public SystemPart
{
public:
    explicit ServicePart(std::shared_ptr<SystemServices> services)
        : m_services(std::move(services))
    {}

    Seen look(const SystemItem& item) override;
    Done apply(const SystemItem& item, const base::Json& now) override;
    Done restore(const SystemItem& item, const base::Json& before) override;

private:
    static const char* word(manage::AtStart a);

    std::shared_ptr<SystemServices> m_services;
};

} // namespace updraft::agent
