#include "AccountPush.h"

#include "Admin.h"
#include "updraft/base/Text.h"
#include "updraft/fleet/BuiltCommand.h"
#include "updraft/fleet/CommandBuilder.h"

#include <optional>
#include <string>

bool AccountPush::read()
{
    using updraft::fleet::AccountChange;
    const auto op = AccountChange::opFrom(m_p.value("op"));

    if (!op || !m_p.isSet("account"))
    {
        return wrong("local-account needs --op lock|unlock|admin|no-admin and --account NAME");
    }

    m_change = { *op, m_p.value("account"), std::nullopt };

    if (*op == AccountChange::Op::Admin && !readMinutes())
    {
        return false;
    }

    if (*op != AccountChange::Op::Admin && m_p.isSet("for"))
    {
        return wrong("--for belongs to --op admin");
    }

    const std::string bad = AccountChange::nameProblem(m_change.name);

    return bad.empty() || wrong(bad);
}

updraft::fleet::BuiltCommand AccountPush::build(const Frame& frame) const
{
    return updraft::fleet::CommandBuilder::buildAccount(m_change, frame.target, frame.now, frame.last, frame.minutes);
}

bool AccountPush::readMinutes()
{
    using updraft::fleet::AccountChange;
    std::int64_t n = 0;

    const std::string text = m_p.value("for");
    if (text != "good" && (!updraft::base::Text::toInt64(text, &n) || !AccountChange::validMinutes(n)))
    {
        return wrong("--op admin needs --for MINUTES (15 or more) or --for good");
    }

    m_change.minutes = int(n);

    return true;
}

bool AccountPush::unusuallyLong() const
{
    updraft::fleet::Command command;
    command.action = updraft::fleet::CommandAction::LocalAccount;
    command.localAccount = m_change;

    return command.unusuallyLong();
}
