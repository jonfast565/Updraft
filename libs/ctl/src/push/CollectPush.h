// +--------------------------------------------------------------------------------------------------+
// | File:        CollectPush.h                                                                       |
// | Description: collect: files the machine's owner listed under a name, or a picture of a VM's      |
// |              screen.                                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Collect.h"

#include <ostream>
#include <string>

// collect: files the machine's owner listed under a name, or a picture of a VM's screen.
class CollectPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    void sayNext(const std::string& id, const Frame& frame, std::ostream& say) const override;

private:
    updraft::fleet::Collect m_collect;
};
