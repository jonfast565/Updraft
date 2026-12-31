// +--------------------------------------------------------------------------------------------------+
// | File:        MessageStart.h                                                                      |
// | Description: Messages for whoever is at this machine.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "PartContext.h"

#include <memory>

namespace updraft::agent
{

class MessageKeeper;

// Messages for whoever is at this machine.
class MessageStart
{
public:
    static void start(const PartContext& c, std::unique_ptr<MessageKeeper>& part);
};

} // namespace updraft::agent
