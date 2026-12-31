// +--------------------------------------------------------------------------------------------------+
// | File:        WakePush.h                                                                          |
// | Description: wake: the machine sends wake packets to hardware addresses.                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Wake.h"

// wake: the machine sends wake packets to hardware addresses.
class WakePush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

    bool hasOutput() const override { return false; }

    int minutes() const override;

private:
    updraft::fleet::Wake m_wake;
};
