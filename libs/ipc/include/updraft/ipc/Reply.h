// +--------------------------------------------------------------------------------------------------+
// | File:        Reply.h                                                                             |
// | Description: Handler outcome: either a result object or an error message.                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ipc/Export.h"

#include <string>

namespace updraft::ipc
{

// Handler outcome: either a result object or an error message.
struct UPDRAFT_IPC_EXPORT Reply
{
    base::Json result = base::Json::Object();
    std::string error;

    bool failed() const { return !error.empty(); }

    static Reply ok(base::Json r = base::Json::Object());
    static Reply fail(std::string e);
};

} // namespace updraft::ipc
