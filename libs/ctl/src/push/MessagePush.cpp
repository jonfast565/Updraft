#include "MessagePush.h"

#include "MessageOption.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <string>

bool MessagePush::read()
{
    std::string why;

    return MessageOption::read(m_p, &m_message, &why) || wrong(why);
}

updraft::fleet::BuiltCommand MessagePush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildMessage(m_message, frame.target, frame.now, frame.last, frame.minutes);
}
