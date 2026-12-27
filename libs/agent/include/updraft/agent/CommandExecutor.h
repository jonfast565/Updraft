#pragma once
#include "updraft/agent/Export.h"
#include "updraft/fleet/CommandSigner.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// What a fleet command may ask of the agent: the engine's own public operations, so every normal safeguard stays.
class UPDRAFT_AGENT_EXPORT CommandTarget
{
public:
    struct JobAnswer
    {
        std::string refusal;  // "" = done or begun; else why not (no-job, not-stoppable, not-pausable, ...)
        bool pending = false; // it takes effect at the work's next safe point
    };

    virtual ~CommandTarget() = default;
    virtual void checkNow() = 0;
    virtual void setPaused(bool paused) = 0;
    virtual std::string deferralReason() const = 0; // "" = automatic work may run now
    virtual std::vector<std::string> productNames() const = 0;
    virtual void acceptLicense(const std::string& product, const std::string& licence) = 0;
    virtual bool install(const std::string& product, const std::string& version) = 0;
    virtual bool rollback(const std::string& product, const std::string& version) = 0;

    // A product this machine does not have: "" when the catalogue lets it in (an install then chooses it), else no-product, not-granted or
    // system-package. installLater() looks at the update source first and then runs the install again.
    virtual std::string offerRefusal(const std::string&) const { return "no-product"; }

    virtual bool installLater(const fleet::Command&) { return false; }

    // uninstall: refusal "" when it is under way; pending: its result follows.
    virtual JobAnswer uninstall(const fleet::Command&) { return { "no-product" }; }

    // run-script: "" when it may start now, else the refusal code; startScript runs it in the background.
    virtual std::string scriptRefusal(const fleet::Script&) const { return "scripts-off"; }

    virtual bool startScript(const fleet::Command&) { return false; }

    // run-script with times of its own: "" when it is planned, else the refusal code.
    virtual std::string scheduleScript(const fleet::Command&) { return "scripts-off"; }

    // message: "" when it waits for the tray app, else the refusal code.
    virtual std::string takeMessage(const fleet::Command&) { return "messages-off"; }

    // local-account: "" when it is under way, else the refusal code.
    virtual std::string changeAccount(const fleet::Command&) { return "accounts-off"; }

    // fetch: the same pair for a file download.
    virtual std::string fetchRefusal(const fleet::Fetch&) const { return "downloads-off"; }

    virtual bool startFetch(const fleet::Command&) { return false; }

    // True when a started fetch waits behind another one (its result is "queued" until it starts).
    virtual bool fetchWaits(const std::string&) const { return false; }

    // netboot: the same pair for the boot server's profiles.
    virtual std::string netbootRefusal(const fleet::Netboot&) const { return "netboot-off"; }

    virtual bool startNetboot(const fleet::Command&) { return false; }

    // packages: the same pair for OS packages; a started command may wait behind others.
    virtual std::string packagesRefusal(const fleet::Packages&) const { return "packages-off"; }

    virtual bool startPackages(const fleet::Command&) { return false; }

    virtual bool packagesWait(const std::string&) const { return false; }

    // vm: the same pair for virtual machines.
    virtual std::string vmsRefusal(const fleet::Vms&) const { return "vms-off"; }

    virtual bool startVms(const fleet::Command&) { return false; }

    // job: stop, pause or resume the work of an earlier command (c.job.command).
    virtual JobAnswer controlJob(const fleet::Command&) { return { "no-job" }; }

    // Who signed the command about to run, as this machine verified it. Anything that names a person uses this, never a
    // name written in the command.
    virtual void beginSigned(const fleet::ApprovedBy&) {}

    // desktop and macro: "" when it was offered to the tray app, else the refusal code.
    virtual std::string startDesk(const fleet::Command&) { return "desktop-off"; }

    virtual std::string startTerminal(const fleet::Command&) { return "terminal-off"; }

    virtual std::string startManage(const fleet::Command&) { return "manage-off"; }

    // restart: "" when it is planned, else the refusal code.
    virtual std::string startRestart(const fleet::Command&) { return "restart-off"; }

    // collect: "" when it is under way, else the refusal code.
    virtual std::string startCollect(const fleet::Command&) { return "collect-off"; }

    // wake: "" when the packets went out, else wake-off, busy, network or send.
    virtual std::string sendWake(const fleet::Command&) { return "wake-off"; }

    virtual void beginCommand(const std::string&) {
    } // the id of the command about to run (an install's log goes under it)
};

// Runs a command that has already been verified (signature, expiry, replay, target). Commands use the target's normal
// operations: signed policy and manifests, health check and automatic rollback, downgrade rules. A command cannot
// install anything the policy would refuse.
class UPDRAFT_AGENT_EXPORT CommandExecutor
{
public:
    struct Result
    {
        std::string outcome; // applied | refused | failed
        std::string code;    // short, no paths or messages: "held", "no-product", "install", "rollback", ""
    };

    explicit CommandExecutor(CommandTarget& target)
        : m_target(target)
    {}

    Result run(const fleet::Command& c);
    Result run(const fleet::VerifiedCommand& v); // tells the target who signed it first

private:
    Result runInstall(const fleet::Command& c);
    Result runRollback(const fleet::Command& c);
    Result runUninstall(const fleet::Command& c);
    Result runScript(const fleet::Command& c);
    Result runFetch(const fleet::Command& c);
    Result runNetboot(const fleet::Command& c);
    Result runPackages(const fleet::Command& c);
    Result runVms(const fleet::Command& c);
    Result runJob(const fleet::Command& c);
    Result runDesk(const fleet::Command& c);
    Result runTerminal(const fleet::Command& c);
    Result runManage(const fleet::Command& c);
    Result runRestart(const fleet::Command& c);
    Result runCollect(const fleet::Command& c);
    Result runWake(const fleet::Command& c);
    Result runMessage(const fleet::Command& c);
    Result runAccount(const fleet::Command& c);

    static Result applied() { return { "applied", {} }; }

    CommandTarget& m_target;
};

} // namespace updraft::agent
