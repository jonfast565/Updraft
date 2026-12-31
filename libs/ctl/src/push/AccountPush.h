// +--------------------------------------------------------------------------------------------------+
// | File:        AccountPush.h                                                                       |
// | Description: local-account: locks an account on the machines, or makes it an administrator.      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/AccountChange.h"

// local-account: locks an account on the machines, or makes it an administrator.
class AccountPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    bool unusuallyLong() const override;

    bool hasOutput() const override { return false; }

private:
    // --for 90 (minutes), or --for good. Never a default: the two are too different.
    bool readMinutes();

    updraft::fleet::AccountChange m_change;
};
