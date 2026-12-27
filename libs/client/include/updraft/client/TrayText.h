// +--------------------------------------------------------------------------------------------------+
// | File:        TrayText.h                                                                          |
// | Description: The words the tray and the window show for an agent's state (pure functions of the  |
// |              agent's JSON, unit-tested).                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/client/Export.h"
#include "updraft/client/TrayState.h"

#include <string>

namespace updraft::client
{

// The words the tray and the window show for an agent's state (pure functions of the agent's JSON, unit-tested).
class UPDRAFT_CLIENT_EXPORT TrayText
{
public:
    static TrayState stateFor(bool connected, const base::Json& status, const base::Json& products);
    static std::string tooltip(TrayState s, const base::Json& status, const base::Json& progress);
    static std::string humanEta(double seconds);
    // "0:14 elapsed · about 0:30 left" from a jobProgress event's elapsed/remaining (empty when it has neither).
    static std::string progressTimeText(const base::Json& progress);

private:
    static std::string working(const base::Json& progress);
};

} // namespace updraft::client
