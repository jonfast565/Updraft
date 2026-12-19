#include "BuiltinOps.h"

#include "updraft/base/Checked.h"
#include "updraft/base/Text.h"
#include "updraft/uds/Files.h"

#include <chrono>
#include <thread>

namespace updraft::uds {

using base::Checked;
using base::Text;

namespace {

OpOutcome opStrCpy(OpEnv &env, const OpArgs &a)
{
    env.setVar(a.a[0], a.a[1]);
    return {};
}

OpOutcome opStrCmp(OpEnv &, const OpArgs &a)
{
    const bool eq = a.a[0] == a.a[1];
    const int eqLabel = 2, neLabel = 3;
    if (eq && !a.a.value(eqLabel).isEmpty()) return OpOutcome::jumpTo(eqLabel);
    if (!eq && !a.a.value(neLabel).isEmpty()) return OpOutcome::jumpTo(neLabel);
    return {};
}

OpOutcome opIntOp(OpEnv &env, const OpArgs &a)
{
    std::int64_t x = 0, y = 0;
    if (!Text::toInt64(Text::trimmedUnicode(a.a[1].toStdString()), &x) || !Text::toInt64(Text::trimmedUnicode(a.a[3].toStdString()), &y)) return OpOutcome::fail(QStringLiteral("IntOp needs integers, got '%1' and '%2'").arg(a.a[1], a.a[3]));
    const QString op = a.a[2];
    std::int64_t r = 0;
    bool overflow = false;
    if (op == u"+") overflow = !Checked::add(x, y, &r);
    else if (op == u"-") overflow = !Checked::sub(x, y, &r);
    else if (op == u"*") overflow = !Checked::mul(x, y, &r);
    else if (op == u"/" || op == u"%") {
        if (y == 0) return OpOutcome::fail(QStringLiteral("division by zero"));
        if (x == Checked::kMin && y == -1) overflow = true;
        else r = op == u"/" ? x / y : x % y;
    } else return OpOutcome::fail(QStringLiteral("unknown IntOp operator '%1'").arg(op));
    if (overflow) return OpOutcome::fail(QStringLiteral("integer overflow in IntOp"));
    env.setVar(a.a[0], QString::fromStdString(std::to_string(r)));
    return {};
}

OpOutcome opSleep(OpEnv &env, const OpArgs &a)
{
    using namespace std::chrono;
    std::int64_t ms = 0;
    if (!Text::toInt64(a.a[0].toStdString(), &ms) || ms < 0 || ms > 600000) return OpOutcome::fail(QStringLiteral("Sleep takes 0..600000 milliseconds"));
    const auto until = steady_clock::now() + milliseconds(ms);
    while (steady_clock::now() < until) {
        if (env.host.cancelled()) return OpOutcome::fail(QStringLiteral("cancelled"));
        std::this_thread::sleep_for(std::min<steady_clock::duration>(milliseconds(20), until - steady_clock::now()));
    }
    return {};
}

OpOutcome opDetailPrint(OpEnv &env, const OpArgs &a)
{
    env.host.detail(a.a[0]);
    return {};
}

OpOutcome opMessageBox(OpEnv &env, const OpArgs &a)
{
    const QString sd = a.flagValue(QStringLiteral("sd"));
    const QString answer = env.host.messageBox(a.a[0], a.a[1], sd);
    const QString id = answer.isEmpty() ? sd : answer;
    for (int i = 2; i < a.a.size(); i += 2)
        if (a.a[i].compare(id, Qt::CaseInsensitive) == 0 && !a.a.value(i + 1).isEmpty()) return OpOutcome::jumpTo(i + 1);
    return {};
}

OpOutcome opIfFileExists(OpEnv &env, const OpArgs &a)
{
    const bool exists = Files::existsAny(env.path(a.a[0]).toStdString());
    if (exists && !a.a.value(1).isEmpty()) return OpOutcome::jumpTo(1);
    if (!exists && !a.a.value(2).isEmpty()) return OpOutcome::jumpTo(2);
    return {};
}

} // namespace

void registerCoreOps(OpRegistry &m)
{
    m.add(QStringLiteral("strcpy"), opStrCpy);
    m.add(QStringLiteral("strcmp"), opStrCmp);
    m.add(QStringLiteral("intop"), opIntOp);
    m.add(QStringLiteral("sleep"), opSleep);
    m.add(QStringLiteral("detailprint"), opDetailPrint);
    m.add(QStringLiteral("messagebox"), opMessageBox);
    m.add(QStringLiteral("iffileexists"), opIfFileExists);
}

} // namespace updraft::uds
