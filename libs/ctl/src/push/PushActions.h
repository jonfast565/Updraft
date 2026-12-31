// +--------------------------------------------------------------------------------------------------+
// | File:        PushActions.h                                                                       |
// | Description: All actions a push can have, each with its class.                                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/CommandAction.h"

#include <algorithm>
#include <memory>

// All actions a push can have, each with its class.
class PushActions
{
public:
    static std::unique_ptr<PushAction> of(updraft::fleet::CommandAction action, const updraft::base::CommandLine& p);

private:
    template <class Push>
    static std::unique_ptr<PushAction> make(const updraft::base::CommandLine& p)
    {
        return std::make_unique<Push>(p);
    }
};
