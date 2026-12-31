#include "FlowCommands.h"

#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"

#include <cstdint>

namespace updraft::legacy
{

using base::Checked;
using base::Text;

CommandGroup::Commands FlowCommands::commands()
{
    return
    {
        { "StrCpy", { by(this, &FlowCommands::strCpy), { 0 } } },
        { "StrCmp", { by(this, &FlowCommands::strCmp), { 2, 3 } } },
        { "IntOp", { by(this, &FlowCommands::intOp), { 0 } } },
        { "DetailPrint", { by(this, &FlowCommands::nothing) } },
        { "MessageBox", { by(this, &FlowCommands::messageBox), { 3, 5 } } },
        { "IfFileExists", { by(this, &FlowCommands::ifFileExists), { 1, 2 } } },
        { "Sleep", { by(this, &FlowCommands::sleep) } },
    };
}

std::string FlowCommands::strCpy(const ScriptCall& c)
{
    m_state.set(c.a[0], c.a[1]);
    return {};
}

std::string FlowCommands::strCmp(const ScriptCall& c)
{
    std::int64_t to = 0;
    if (Text::toInt64(c.arg(c.a[0] == c.a[1] ? 2 : 3), &to))
    {
        m_state.jumpTo(int(to));
    }

    return {};
}

std::string FlowCommands::intOp(const ScriptCall& c)
{
    std::int64_t x = 0;
    std::int64_t y = 0;
    std::int64_t r = 0;

    if (!Text::toInt64(Text::trimmed(c.a[1]), &x) || !Text::toInt64(Text::trimmed(c.a[3]), &y))
    {
        return "'" + c.a[1] + "' and '" + c.a[3] + "' must be whole numbers";
    }

    const std::string& op = c.a[2];

    if ((op == "/" || op == "%") && y == 0)
    {
        return "division by zero";
    }

    bool ok = !(y == -1 && x == Checked::kMin);

    if (op == "+")
    {
        ok = Checked::add(x, y, &r);
    }
    else if (op == "-")
    {
        ok = Checked::sub(x, y, &r);
    }
    else if (op == "*")
    {
        ok = Checked::mul(x, y, &r);
    }
    else if (op != "/" && op != "%")
    {
        return "unknown operator '" + op + "'";
    }
    else if (ok)
    {
        r = op == "/" ? x / y : x % y;
    }

    if (!ok)
    {
        return "the number is too large";
    }

    m_state.set(c.a[0], std::to_string(r));
    return {};
}

std::string FlowCommands::nothing(const ScriptCall&)
{
    return {};
}

// Nobody is asked: the answer the script gives for a silent run.
std::string FlowCommands::messageBox(const ScriptCall& c)
{
    for (std::size_t i = 2; i + 1 < c.a.size(); i += 2)
    {
        std::int64_t to = 0;
        if (Text::equalsIgnoreCase(c.a[i], c.flag("sd")) && Text::toInt64(c.a[i + 1], &to))
        {
            m_state.jumpTo(int(to));
            break;
        }
    }

    return {};
}

std::string FlowCommands::sleep(const ScriptCall& c)
{
    std::int64_t ms = 0;

    if (!Text::toInt64(c.a[0], &ms) || ms < 0 || ms > 600000)
    {
        return "0 to 600000 milliseconds, not " + c.a[0];
    }

    m_ground.computer.wait(int(ms));
    return {};
}

std::string FlowCommands::ifFileExists(const ScriptCall& c)
{
    std::int64_t to = 0;
    const std::string& label = c.arg(m_ground.there(m_state.path(c.a[0])) ? 1 : 2);
    if (Text::toInt64(label, &to))
    {
        m_state.jumpTo(int(to));
    }

    return {};
}

} // namespace updraft::legacy
