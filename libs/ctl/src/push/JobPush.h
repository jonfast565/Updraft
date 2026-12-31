// +--------------------------------------------------------------------------------------------------+
// | File:        JobPush.h                                                                           |
// | Description: job --op stop|pause|resume --job ID: the work of the command ID (its id, as push    |
// |              printed it).                                                                        |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/JobControl.h"

#include <ostream>
#include <string>

// job --op stop|pause|resume --job ID: the work of the command ID (its id, as push printed it).
class JobPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

    bool hasOutput() const override { return false; }

    void sayQueued(const std::string& id, std::ostream& say) const override;

private:
    updraft::fleet::JobControl m_job;
};
