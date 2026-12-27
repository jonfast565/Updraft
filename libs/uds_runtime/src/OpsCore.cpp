#include "BuiltinOps.h"

#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <algorithm>
#include <chrono>
#include <thread>

namespace updraft::uds
{

using base::Checked;
using base::Text;

namespace
{

OpOutcome opStrCpy(OpEnv& env, const OpArgs& a)
{
    env.setVar(a.a[0], a.a[1]);
    return {};
}

OpOutcome opStrCmp(OpEnv&, const OpArgs& a)
{
    // byte equality of valid UTF-8 is UTF-16 equality: interpolated text is always valid
    const bool eq = a.a[0] == a.a[1];
    const int eqLabel = 2;
    const int neLabel = 3;

    if (eq && !a.arg(eqLabel).empty())
    {
        return OpOutcome::jumpTo(eqLabel);
    }

    if (!eq && !a.arg(neLabel).empty())
    {
        return OpOutcome::jumpTo(neLabel);
    }

    return {};
}

OpOutcome opIntOp(OpEnv& env, const OpArgs& a)
{
    std::int64_t x = 0;
    std::int64_t y = 0;

    if (!Text::toInt64(Text::trimmedUnicode(a.a[1]), &x) || !Text::toInt64(Text::trimmedUnicode(a.a[3]), &y))
    {
        return OpOutcome::fail("IntOp needs integers, got '" + a.a[1] + "' and '" + a.a[3] + "'");
    }

    const std::string& op = a.a[2];
    std::int64_t r = 0;
    bool overflow = false;

    if (op == "+")
    {
        overflow = !Checked::add(x, y, &r);
    }
    else if (op == "-")
    {
        overflow = !Checked::sub(x, y, &r);
    }
    else if (op == "*")
    {
        overflow = !Checked::mul(x, y, &r);
    }
    else if (op == "/" || op == "%")
    {
        if (y == 0)
        {
            return OpOutcome::fail("division by zero");
        }

        if (x == Checked::kMin && y == -1)
        {
            overflow = true;
        }
        else
        {
            r = op == "/" ? x / y : x % y;
        }
    }
    else
    {
        return OpOutcome::fail("unknown IntOp operator '" + op + "'");
    }

    if (overflow)
    {
        return OpOutcome::fail("integer overflow in IntOp");
    }

    env.setVar(a.a[0], std::to_string(r));
    return {};
}

OpOutcome opSleep(OpEnv& env, const OpArgs& a)
{
    using namespace std::chrono;
    std::int64_t ms = 0;

    if (!Text::toInt64(a.a[0], &ms) || ms < 0 || ms > 600000)
    {
        return OpOutcome::fail("Sleep takes 0..600000 milliseconds");
    }

    const auto until = steady_clock::now() + milliseconds(ms);
    while (steady_clock::now() < until)
    {
        if (env.host.cancelled())
        {
            return OpOutcome::fail("cancelled");
        }

        std::this_thread::sleep_for(std::min<steady_clock::duration>(milliseconds(20), until - steady_clock::now()));
    }

    return {};
}

OpOutcome opDetailPrint(OpEnv& env, const OpArgs& a)
{
    env.note(a.a[0]);
    return {};
}

OpOutcome opMessageBox(OpEnv& env, const OpArgs& a)
{
    const std::string sd = a.flagValue("sd");
    const std::string answer = env.host.messageBox(a.a[0], a.a[1], sd);
    const std::string id = answer.empty() ? sd : answer;
    for (std::size_t i = 2; i < a.a.size(); i += 2)
    {
        if (Text::equalsIgnoreCase(a.a[i], id) && !a.arg(i + 1).empty())
        {
            return OpOutcome::jumpTo(int(i + 1));
        }
    }

    return {};
}

OpOutcome opIfFileExists(OpEnv& env, const OpArgs& a)
{
    const bool exists = Files::existsAny(env.path(a.a[0]));

    if (exists && !a.arg(1).empty())
    {
        return OpOutcome::jumpTo(1);
    }

    if (!exists && !a.arg(2).empty())
    {
        return OpOutcome::jumpTo(2);
    }

    return {};
}

} // namespace

void registerCoreOps(OpRegistry& m)
{
    m.add("strcpy", opStrCpy);
    m.add("strcmp", opStrCmp);
    m.add("intop", opIntOp);
    m.add("sleep", opSleep);
    m.add("detailprint", opDetailPrint);
    m.add("messagebox", opMessageBox);
    m.add("iffileexists", opIfFileExists);
}

} // namespace updraft::uds
