#include "BuiltinOps.h"

#include <QElapsedTimer>
#include <QtNumeric>
#include <QFileInfo>
#include <QThread>
#include <limits>

namespace updraft::uds {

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
    bool okA = false, okB = false;
    const qint64 x = a.a[1].trimmed().toLongLong(&okA), y = a.a[3].trimmed().toLongLong(&okB);
    if (!okA || !okB) return OpOutcome::fail(QStringLiteral("IntOp needs integers, got '%1' and '%2'").arg(a.a[1], a.a[3]));
    const QString op = a.a[2];
    qint64 r = 0;
    bool overflow = false;
    if (op == u"+") overflow = qAddOverflow(x, y, &r);
    else if (op == u"-") overflow = qSubOverflow(x, y, &r);
    else if (op == u"*") overflow = qMulOverflow(x, y, &r);
    else if (op == u"/" || op == u"%") {
        if (y == 0) return OpOutcome::fail(QStringLiteral("division by zero"));
        if (x == std::numeric_limits<qint64>::min() && y == -1) overflow = true;
        else r = op == u"/" ? x / y : x % y;
    } else return OpOutcome::fail(QStringLiteral("unknown IntOp operator '%1'").arg(op));
    if (overflow) return OpOutcome::fail(QStringLiteral("integer overflow in IntOp"));
    env.setVar(a.a[0], QString::number(r));
    return {};
}

OpOutcome opSleep(OpEnv &env, const OpArgs &a)
{
    bool ok = false;
    const qint64 ms = a.a[0].toLongLong(&ok);
    if (!ok || ms < 0 || ms > 600000) return OpOutcome::fail(QStringLiteral("Sleep takes 0..600000 milliseconds"));
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) {
        if (env.host.cancelled()) return OpOutcome::fail(QStringLiteral("cancelled"));
        QThread::msleep(uint(std::min<qint64>(20, ms - t.elapsed())));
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
    const QFileInfo fi(env.path(a.a[0]));
    const bool exists = fi.exists() || fi.isSymLink();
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
