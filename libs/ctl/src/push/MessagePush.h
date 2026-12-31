// +--------------------------------------------------------------------------------------------------+
// | File:        MessagePush.h                                                                       |
// | Description: message: for the people at the machines.                                            |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-31                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "push/PushAction.h"
#include "updraft/fleet/UserMessage.h"

// message: for the people at the machines.
class MessagePush : public PushAction
{
public:
    using PushAction::PushAction;

    bool read() override;
    updraft::fleet::BuiltCommand build(const Frame& frame) const override;

    bool hasOutput() const override { return false; }

private:
    updraft::fleet::UserMessage m_message;
};
