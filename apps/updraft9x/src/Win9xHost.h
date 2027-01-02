// +--------------------------------------------------------------------------------------------------+
// | File:        Win9xHost.h                                                                         |
// | Description: Windows 3.1 to Me (updraft9x.exe) and NT 3.1 to 8.1 (updraftnt.exe): programs       |
// |              through CreateProcess, scripts through COMMAND.COM or, from NT on, cmd.exe.         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2027-01-02                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "NtFeatures.h"
#include "NtRestarter.h"
#include "NtSystem.h"
#include "Tls.h"
#include "updraft/legacy/Host.h"
#include "updraft/legacy/ProgressFile.h"
#include "updraft/legacy/RunRequest.h"
#include "updraft/legacy/RunResult.h"
#include "updraft/legacy/SignerCheck.h"
#include "updraft/legacy/Step.h"
#include "updraft/legacy/WebAccess.h"
#include "updraft/stuffit/Stream.h"
#include "WinComputer.h"
#include "WinDisks.h"
#include "WinRestarter.h"
#include "WinScreen.h"
#include "WinSystem.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::win9x
{

// Windows 3.1 to Me (updraft9x.exe) and NT 3.1 to 8.1 (updraftnt.exe): programs through CreateProcess, scripts through
// COMMAND.COM or, from NT on, cmd.exe.
class Win9xHost : public legacy::Host, private legacy::SignerCheck, private legacy::WebAccess
{
public:
    legacy::Paths paths() const override { return legacy::Paths(legacy::Paths::Style::Windows); }

    std::string platform() const override { return UPDRAFT_PLATFORM; }

    void working(const std::string& what) override
    {
        m_progress.working(what);
        NtSystem::yield();
    }

    void step(const legacy::Step& step) override { m_progress.step(step); }

    void progress(int percent) override
    {
        m_progress.progress(percent);
        NtSystem::yield();
    }

    legacy::Computer* computer() override { return &m_computer; }

    legacy::DiskCalls* disks() override { return &m_disks; }

    const legacy::SystemAccess* system() const override { return NtSystem::win31() ? nullptr : &m_system; }

    legacy::Screen* screen() override { return &m_screen; }

    legacy::Restarter* restarter() override
    {
        return NtSystem::version() > 0 ? static_cast<legacy::Restarter*>(&m_ntRestarter) : &m_restarter;
    }

    std::string program() const override { return programFolder() + "\\" + NtSystem::client(); }

    OwnWay ownWay() const override;
    std::string machineName() const override;
    ComputerDetails details() const override;
    std::vector<Volume> volumes() const override;

    bool tellsPeople() const override { return true; }

    bool listsPrograms() const override { return true; } // its window does (WinPrograms)

    bool restartsServices() const override { return NtSystem::version() > 0; }

    bool canTell() override { return m_screen.problem(false).empty(); }

    Heard tell(const Notice& notice) override;
    std::int64_t uptimeMilliseconds() const override;
    bool makeFolder(const std::string& path) override;
    std::unique_ptr<legacy::Stream>
    openPrivate(const std::string& path) override; // for administrators, from Windows 2000 on
    std::string systemVersion() const override;

    std::string systemName() const override
    {
        const DWORD version = GetVersion();

        return windowsName(int(version & 0xff), int(version >> 8 & 0xff), !(version & 0x80000000), systemVersion());
    }

    std::vector<Listed> list(const std::string& folder) override;
    std::unique_ptr<legacy::Stream> openLog(const std::string& path) override;
    std::string realPath(const std::string& folder) const override;
    std::string printed(const std::string& output) const override; // DOS characters
    std::unique_ptr<legacy::Stream> connect(const std::string& server, int port, std::string* why) override;

    std::unique_ptr<legacy::Datagrams> datagrams() override;
    std::string refusal(const InstallerSpec& spec, const std::string& extension) const override;

    legacy::Charset::Name charset() const override { return legacy::Charset::Name::Windows1252; }

    legacy::RunResult run(const legacy::RunRequest& request) override;
    legacy::RunResult runInstalled(const legacy::RunRequest& request) override;

    bool tellsHowItEnded(const std::string&) const override { return true; }

    legacy::ProxySettings proxies() const override;
    const legacy::WebAccess* web() const override;

    // 3.1 to NT 4 have no https of their own, and XP's is too old for today's servers.
    bool securesItself() const override { return true; }

    std::unique_ptr<legacy::Stream> secured(std::unique_ptr<legacy::Stream> plain, const std::string& server,
                                            std::string* why) override;

    legacy::SignerCheck* signers() override { return this; }

    static std::string programFolder(); // where updraft9x.exe is
    // An administrator runs what the settings say: "" when nobody else can change them, else why not.
    static std::string distrust(const std::string& folder);

protected:
    bool commit(std::FILE* file) override;

private:
    // SignerCheck
    bool checks(const InstallerSpec::Signer& signer, const std::string& extension) const override;
    std::string problem(const std::string& file, const InstallerSpec::Signer& signer) override;

    // WebAccess
    std::unique_ptr<legacy::Stream> fetch(const legacy::Address& file, const std::optional<legacy::Proxy>& proxy,
                                          Answer* answer, std::string* why) const override;

    struct Ended
    {
        bool started = false;
        bool inTime = false;
        unsigned long code = 0;
        std::string error;
    };

    static Ended start(std::string line, const legacy::RunRequest& request, bool minimized);
    static legacy::RunResult runProgram(const legacy::RunRequest& request);
    static std::string commandCom();
    static legacy::RunResult runScript(const legacy::RunRequest& request);
    static legacy::RunResult runCommandScript(const legacy::RunRequest& request); // from NT on
    static legacy::RunResult judge(const Ended& e, const legacy::RunRequest& request, bool trusted);

    legacy::ProgressFile m_progress{ *this, programFolder() + "\\progress.ini" };
    legacy::Tls m_tls{ *this, programFolder() };
    WinComputer m_computer;
    WinDisks m_disks{ m_computer };
    WinSystem m_system;
    WinScreen m_screen;
    WinRestarter m_restarter{ programFolder() };
    NtRestarter m_ntRestarter;
};

} // namespace updraft::win9x
