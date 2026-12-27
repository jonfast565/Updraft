// +--------------------------------------------------------------------------------------------------+
// | File:        EngineEvent.h                                                                       |
// | Description: The engine's events in order, as {name, params}.                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"

#include <string>

using namespace updraft;

namespace agenttest
{

// The engine's events in order, as {name, params}.
struct EngineEvent
{
    std::string name;
    updraft::base::Json params;
};

} // namespace agenttest

using namespace agenttest;
