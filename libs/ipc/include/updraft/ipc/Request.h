// +--------------------------------------------------------------------------------------------------+
// | File:        Request.h                                                                           |
// | Description: A request as the server reads it.                                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/ipc/Export.h"

#include <optional>
#include <string>

namespace updraft::ipc
{

// A request as the server reads it. `id` is echoed back verbatim (absent stays absent).
struct UPDRAFT_IPC_EXPORT Request
{
    std::optional<base::Json> id;
    std::string method;
    base::Json params = base::Json::Object();
};

} // namespace updraft::ipc
