// +--------------------------------------------------------------------------------------------------+
// | File:        VmPush.h                                                                            |
// | Description: vm: virtual machines on a VM host, from a file or by --op.                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Vms.h"

// vm: virtual machines on a VM host, from a file or by --op.
class VmPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    bool confirmed() const override;
    int minutes() const override;

private:
    // --op copy --vm NAME --as NEW ... --hypervisor NAME --network NAME: new VMs from one the agent made.
    bool readCopy();
    bool readAdopt();
    // --op start|stop|suspend|resume|delete --vm NAME ..., or snapshot|revert|delete-snapshot with --snapshot NAME too:
    // one op on VMs the agent made, with no file.
    bool readOp();

    updraft::fleet::Vms m_vms;
};
