// +--------------------------------------------------------------------------------------------------+
// | File:        ScriptPush.h                                                                        |
// | Description: run-script: once, or at times of its own.                                           |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/Script.h"
#include "updraft/fleet/TaskSchedule.h"

#include <optional>
#include <string>

// run-script: once, or at times of its own.
class ScriptPush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

    bool repeats() const override { return true; }

    bool sealed() const override { return true; }

    bool hasOutput() const override { return !m_times; }

    void sayNext(const std::string& id, const Frame& frame, std::ostream& say) const override;

private:
    bool readTimes();

    updraft::fleet::Script m_script;
    std::optional<updraft::fleet::TaskSchedule> m_times;
};
