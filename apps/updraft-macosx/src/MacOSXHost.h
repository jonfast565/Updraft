// +--------------------------------------------------------------------------------------------------+
// | File:        MacOSXHost.h                                                                        |
// | Description: Mac OS X on PowerPC and Intel: packages through installer, applications from        |
// |              StuffIt archives and disk images, shell scripts and AppleScripts.                   |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-01                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacOSXComputer.h"
#include "MacOSXDisks.h"
#include "MacOSXRestarter.h"
#include "MacSystem.h"
#include "ScreenHelper.h"
#include "SystemWeb.h"
#include "Tls.h"
#include "updraft/legacy/FarScreen.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/ProgressFile.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/SignerCheck.h"
#include "updraft/legacy/Step.h"
#include "updraft/legacy/WebAccess.h"
#include "updraft/stuffit/Stream.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::macosx
{

// Mac OS X on PowerPC and Intel: packages through installer, applications from StuffIt archives and disk images, shell
// scripts and AppleScripts. Only calls that Mac OS X 10.4 has.
class MacOSXHost : public legacy::Host, private legacy::SignerCheck, private legacy::WebAccess
{
public:
    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Posix); }
#ifdef __ppc__
    std::string platform() const override { return "macosx-ppc"; }
#else
    std::string platform() const override { return "macosx-x86"; } // 32 and 64 bit
#endif
    legacy::SignerCheck* signers() override { return this; }

    void working(const std::string& what) override { m_progress.working(what); }

    void step(const legacy::Step& step) override { m_progress.step(step); }

    void progress(int percent) override { m_progress.progress(percent); }

    legacy::Computer* computer() override { return &m_computer; }

    legacy::DiskCalls* disks() override { return &m_disks; }

    legacy::Screen* screen() override { return m_helper.there() ? &m_screen : nullptr; }

    const legacy::SystemAccess* system() const override { return &m_system; }

    std::string program() const override { return programFolder() + "/updraft-client"; }

    std::string machineName() const override;
    ComputerDetails details() const override;
    std::vector<Volume> volumes() const override;

    bool tellsPeople() const override { return true; }

    bool listsPrograms() const override { return true; } // the window does (MacPrograms)

    bool canTell() override { return !person().empty(); }

    Heard tell(const Notice& notice) override;

    legacy::Restarter* restarter() override { return &m_restarter; }

    std::int64_t uptimeMilliseconds() const override;
    bool makeFolder(const std::string& path) override;
    bool rename(const std::string& from, const std::string& to) override;
    std::unique_ptr<legacy::Stream> openPrivate(const std::string& path) override;
    std::string systemVersion() const override;

    std::string systemName() const override
    {
        const std::string text = systemVersion();

        return text.empty() ? text : "Mac OS X " + text;
    }

    std::vector<Listed> list(const std::string& folder) override;
    std::unique_ptr<legacy::Stream> openLog(const std::string& path) override;
    std::string realPath(const std::string& folder) const override;
    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override;

    std::unique_ptr<legacy::Datagrams> datagrams() override;
    std::string refusal(const InstallerSpec& spec, const std::string& extension) const override;
    legacy::RunResult run(const legacy::RunRequest& request) override;
    legacy::RunResult runInstalled(const legacy::RunRequest& request) override;

    bool tellsHowItEnded(const std::string&) const override { return true; }

    bool replaces(const std::string& extension) const override;
    legacy::ProxySettings proxies() const override;

    const legacy::WebAccess* web() const override { return this; }

    // Up to 10.8 the system speaks TLS 1.0 only, which today's servers refuse.
    bool securesItself() const override { return true; }

    std::unique_ptr<legacy::Stream> secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                            std::string* why) override;

    legacy::Charset::Name charset() const override { return legacy::Charset::Name::MacRoman; }

    // Runs a program of this Mac to its end or to the time limit, in a clean environment and without input.
    static legacy::RunResult execute(std::vector<std::string> line, const std::string& folder, int timeoutSeconds,
                                     const std::string& output = {});

    static std::vector<std::string> packageLine(const std::string& package)
    {
        return { "/usr/sbin/installer", "-pkg", package, "-target", "/" };
    }

    static std::string programFolder(); // where updraft-client is
    // Run by root, the settings decide what root runs: "" when only root can change them, else why not.
    static std::string distrust(const std::string& folder);

protected:
    bool commit(std::FILE* file) override;

private:
    // SignerCheck
    bool checks(const InstallerSpec::Signer& signer, const std::string& extension) const override;
    std::string problem(const std::string& file, const InstallerSpec::Signer& signer) override;

    // WebAccess
    std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& own,
                                          Answer* answer, std::string* why) const override
    {
        return SystemWeb::fetch(file, own, kPatience, answer, why);
    }

    legacy::FarScreen::Ground ground(); // of m_screen: its helper, and this system's clock
    static std::string person();        // who is at the screen, "" = nobody
    static std::vector<std::string> commandLine(const legacy::RunRequest& request);
    [[noreturn]] static void become(char* const* argv, const char* folder, int output);
    static legacy::RunResult resultOf(int status); // as waitpid gives it, of one that ended by itself
    static legacy::RunResult wait(int child, int seconds);

    legacy::ProgressFile m_progress{ *this, programFolder() + "/progress.ini" };
    legacy::Tls m_tls{ *this, programFolder() };
    MacOSXComputer m_computer;
    MacOSXDisks m_disks;
    MacSystem m_system;
    MacOSXRestarter m_restarter;
    ScreenHelper m_helper{ programFolder() + "/Updraft Screen.app/Contents/MacOS/Updraft Screen", systemVersion() };
    legacy::FarScreen m_screen{ ground() };
};

} // namespace updraft::macosx
