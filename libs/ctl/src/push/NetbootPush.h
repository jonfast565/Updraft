// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootPush.h                                                                       |
// | Description: netboot --profiles FILE: the boot server's whole set of profiles ({"profiles": []}  |
// |              clears it).                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Netboot.h"

// netboot --profiles FILE: the boot server's whole set of profiles ({"profiles": []} clears it).
class NetbootPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

private:
    updraft::fleet::Netboot m_netboot;
};
