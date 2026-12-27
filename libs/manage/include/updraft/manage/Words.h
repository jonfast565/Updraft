// +--------------------------------------------------------------------------------------------------+
// | File:        Words.h                                                                             |
// | Description: The words for service actions as they are written into the record.                  |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/manage/Export.h"
#include "updraft/manage/ServiceOp.h"

namespace updraft::manage
{

class UPDRAFT_MANAGE_EXPORT Words
{
public:
    static const char* of(ServiceOp op); // Start, Stop, ...: for the record
};

} // namespace updraft::manage
