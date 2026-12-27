// +--------------------------------------------------------------------------------------------------+
// | File:        EventText.h                                                                         |
// | Description: The title of one kind of audit event and how its details are worded.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/fleet/AuditEntry.h"

namespace updraft::fleet
{

struct EventText
{
    const char* event;
    const char* title;
    std::string (*details)(const AuditEntry&);
};

} // namespace updraft::fleet
