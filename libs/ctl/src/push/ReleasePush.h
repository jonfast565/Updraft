// +--------------------------------------------------------------------------------------------------+
// | File:        ReleasePush.h                                                                       |
// | Description: install, rollback, uninstall, check-now, pause, resume, restart: what needs a       |
// |              product and a version at most.                                                      |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/CommandAction.h"

// install, rollback, uninstall, check-now, pause, resume, restart: what needs a product and a version at most.
class ReleasePush : public PushAction
{
public:
    ReleasePush(updraft::fleet::CommandAction action, const updraft::base::CommandLine& p)
        : PushAction(p),
          m_action(action)
    {}

    updraft::fleet::BuiltCommand build(const Frame& frame) const override;
    bool hasOutput() const override;

private:
    updraft::fleet::CommandAction m_action;
};
