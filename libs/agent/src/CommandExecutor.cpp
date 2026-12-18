#include "updraft/agent/CommandExecutor.h"

namespace updraft::agent {

CommandExecutor::Result CommandExecutor::run(const fleet::Command &c)
{
    using fleet::CommandAction;
    switch (c.action) {
    case CommandAction::CheckNow: m_engine.checkNow(); return applied();
    case CommandAction::Pause: m_engine.setPaused(true); return applied();
    case CommandAction::Resume: m_engine.setPaused(false); return applied();
    case CommandAction::Install: return runInstall(c);
    case CommandAction::Rollback: return runRollback(c);
    }
    return {QStringLiteral("refused"), QStringLiteral("unknown")};
}

CommandExecutor::Result CommandExecutor::runInstall(const fleet::Command &c)
{
    const QStringList names = [&] { QStringList n; for (const ProductConfig &p : m_engine.config().products) n << p.name; return n; }();
    if (!names.contains(c.product)) return {QStringLiteral("refused"), QStringLiteral("no-product")};
    // A manual install never waits for the window; unless the operator said to override it, a held machine refuses instead.
    if (!c.overrideWindow && !m_engine.deferralReason().isEmpty()) return {QStringLiteral("refused"), QStringLiteral("held")};
    QString err;
    if (!c.acceptLicense.isEmpty()) m_engine.acceptLicense(c.product, c.acceptLicense);
    if (!m_engine.install(c.product, c.version, &err)) return {QStringLiteral("failed"), QStringLiteral("install")};
    return applied();
}

CommandExecutor::Result CommandExecutor::runRollback(const fleet::Command &c)
{
    QString err;
    if (!m_engine.rollback(c.product, c.version, &err)) return {QStringLiteral("failed"), QStringLiteral("rollback")};
    return applied();
}

} // namespace updraft::agent
