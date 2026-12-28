#include "updraft/agent/CommandExecutor.h"

#include "updraft/agent/CommandTarget.h"

#include <algorithm>

namespace updraft::agent
{

CommandExecutor::Result CommandExecutor::run(const fleet::Command& c)
{
    using fleet::CommandAction;

    m_target.beginCommand(c.id);

    switch (c.action)
    {
    case CommandAction::CheckNow:
        m_target.checkNow();
        return applied();
    case CommandAction::Pause:
        m_target.setPaused(true);
        return applied();
    case CommandAction::Resume:
        m_target.setPaused(false);
        return applied();
    case CommandAction::Install:
        return runInstall(c);
    case CommandAction::Rollback:
        return runRollback(c);
    case CommandAction::RunScript:
        return runScript(c);
    case CommandAction::Fetch:
        return runFetch(c);
    case CommandAction::Netboot:
        return runNetboot(c);
    case CommandAction::Packages:
        return runPackages(c);
    case CommandAction::Vm:
        return runVms(c);
    case CommandAction::Job:
        return runJob(c);
    case CommandAction::Desktop:
    case CommandAction::Macro:
        return runDesk(c);
    case CommandAction::Terminal:
        return runTerminal(c);
    case CommandAction::Manage:
        return runManage(c);
    case CommandAction::Restart:
        return runRestart(c);
    case CommandAction::Collect:
        return runCollect(c);
    case CommandAction::Wake:
        return runWake(c);
    case CommandAction::Uninstall:
        return runUninstall(c);
    case CommandAction::Message:
        return runMessage(c);
    case CommandAction::LocalAccount:
        return runAccount(c);
    }

    return { "refused", "unknown" };
}

CommandExecutor::Result CommandExecutor::run(const fleet::VerifiedCommand& v)
{
    if (!v.command)
    {
        return { "refused", "unverified" };
    }

    m_target.beginSigned(v.approvedBy);
    return run(*v.command);
}

CommandExecutor::Result CommandExecutor::runInstall(const fleet::Command& c)
{
    const std::vector<std::string> names = m_target.productNames();
    if (std::ranges::find(names, c.product) == names.end())
    {
        const std::string why = m_target.offerRefusal(c.product);

        // it may have been published a moment ago
        if (!why.empty() && why != "system-package" && m_target.installLater(c))
        {
            return { "applied", "started" };
        }

        if (!why.empty())
        {
            return { "refused", why };
        }
    }

    // A manual install never waits for the window; unless the operator said to override it, a held machine refuses
    // instead.
    if (!c.overrideWindow && !m_target.deferralReason().empty())
    {
        return { "refused", "held" };
    }

    if (!c.acceptLicense.empty())
    {
        m_target.acceptLicense(c.product, c.acceptLicense);
    }

    if (!m_target.install(c.product, c.version))
    {
        return { "failed", "install" };
    }

    return applied();
}

CommandExecutor::Result CommandExecutor::runRollback(const fleet::Command& c)
{
    if (!m_target.rollback(c.product, c.version))
    {
        return { "failed", "rollback" };
    }

    return applied();
}

CommandExecutor::Result CommandExecutor::runUninstall(const fleet::Command& c)
{
    const CommandTarget::JobAnswer answer = m_target.uninstall(c);

    if (!answer.refusal.empty())
    {
        return { "refused", answer.refusal };
    }

    return { "applied", answer.pending ? "started" : "" };
}

// The first result says the script started; the final one, with exit code and checks, replaces it when the script ends.
// The download goes on in the background; "started" now ("queued" while another fetch runs), its final result (and
// progress as output) later.
CommandExecutor::Result CommandExecutor::runFetch(const fleet::Command& c)
{
    if (const std::string why = m_target.fetchRefusal(c.fetch); !why.empty())
    {
        return { "refused", why };
    }

    if (!m_target.startFetch(c))
    {
        return { "failed", "start" };
    }

    return { "applied", m_target.fetchWaits(c.id) ? "queued" : "started" };
}

// The boot server serves the profiles from now on; its final result comes when every machine has called back.
CommandExecutor::Result CommandExecutor::runNetboot(const fleet::Command& c)
{
    if (const std::string why = m_target.netbootRefusal(c.netboot); !why.empty())
    {
        return { "refused", why };
    }

    if (!m_target.startNetboot(c))
    {
        return { "failed", "start" };
    }

    return { "applied", "started" };
}

// The package manager runs in the background, one command at a time; the final result says what is installed now.
CommandExecutor::Result CommandExecutor::runPackages(const fleet::Command& c)
{
    if (const std::string why = m_target.packagesRefusal(c.packages); !why.empty())
    {
        return { "refused", why };
    }

    if (!m_target.startPackages(c))
    {
        return { "failed", "start" };
    }

    return { "applied", m_target.packagesWait(c.id) ? "queued" : "started" };
}

// The hypervisor works in the background; one output line per VM, then the final result.
CommandExecutor::Result CommandExecutor::runVms(const fleet::Command& c)
{
    if (const std::string why = m_target.vmsRefusal(c.vms); !why.empty())
    {
        return { "refused", why };
    }

    if (!m_target.startVms(c))
    {
        return { "failed", "start" };
    }

    return { "applied", "started" };
}

// Applied when the work has stopped, paused or gone on ("pending" when that happens at its next safe point: the work's
// own result says when); refused with the reason when the work is not here or its kind does not allow it.
CommandExecutor::Result CommandExecutor::runJob(const fleet::Command& c)
{
    const CommandTarget::JobAnswer answer = m_target.controlJob(c);

    if (!answer.refusal.empty())
    {
        return { "refused", answer.refusal };
    }

    return { "applied", answer.pending ? "pending" : "" };
}

// The tray app asks the person and does the work; the final result comes when the session or macro ends.
CommandExecutor::Result CommandExecutor::runDesk(const fleet::Command& c)
{
    const std::string why = m_target.startDesk(c);

    return why.empty() ? Result{ "applied", "started" } : Result{ "refused", why };
}

// The agent joins the relay and waits for the console there; the final result comes when the terminal ends.
CommandExecutor::Result CommandExecutor::runTerminal(const fleet::Command& c)
{
    const std::string why = m_target.startTerminal(c);

    return why.empty() ? Result{ "applied", "started" } : Result{ "refused", why };
}

CommandExecutor::Result CommandExecutor::runManage(const fleet::Command& c)
{
    const std::string why = m_target.startManage(c);

    return why.empty() ? Result{ "applied", "started" } : Result{ "refused", why };
}

// Planned, never at once: the person at the machine is warned first. The final result comes after the machine has
// started again.
CommandExecutor::Result CommandExecutor::runRestart(const fleet::Command& c)
{
    const std::string why = m_target.startRestart(c);

    return why.empty() ? Result{ "applied", "queued" } : Result{ "refused", why };
}

CommandExecutor::Result CommandExecutor::runCollect(const fleet::Command& c)
{
    const std::string why = m_target.startCollect(c);

    return why.empty() ? Result{ "applied", "started" } : Result{ "refused", why };
}

// "sent" is all there is to say: nothing answers a wake packet. The machine shows itself at its next report.
CommandExecutor::Result CommandExecutor::runWake(const fleet::Command& c)
{
    const std::string why = m_target.sendWake(c);

    if (why.empty())
    {
        return { "applied", "sent" };
    }

    return { why == "wake-off" || why == "busy" ? "refused" : "failed", why };
}

// The final result comes when the tray app has shown it, or its time is over.
CommandExecutor::Result CommandExecutor::runMessage(const fleet::Command& c)
{
    const std::string why = m_target.takeMessage(c);

    return why.empty() ? Result{ "applied", "queued" } : Result{ "refused", why };
}

// The final result comes when the account was looked at, changed and looked at again.
CommandExecutor::Result CommandExecutor::runAccount(const fleet::Command& c)
{
    const std::string why = m_target.changeAccount(c);

    return why.empty() ? Result{ "applied", "started" } : Result{ "refused", why };
}

// With a schedule nothing runs now: every run gets an id and results of its own (fleet::TaskRun).
CommandExecutor::Result CommandExecutor::runScript(const fleet::Command& c)
{
    if (c.schedule)
    {
        const std::string why = m_target.scheduleScript(c);

        return why.empty() ? Result{ "applied", "scheduled" } : Result{ "refused", why };
    }

    if (const std::string why = m_target.scriptRefusal(c.script); !why.empty())
    {
        return { "refused", why };
    }

    if (!m_target.startScript(c))
    {
        return { "failed", "start" };
    }

    return { "applied", "started" };
}

} // namespace updraft::agent
