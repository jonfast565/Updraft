// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptStart.h                                                                       |
// | Description: Signed scripts.                                                                     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"

#include <memory>

namespace updraft::agent
{

class ScriptThread;

// Signed scripts.
class ScriptStart
{
public:
    static std::unique_ptr<ScriptThread> make(const PartContext& c);
};

} // namespace updraft::agent
