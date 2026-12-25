#pragma once
#include "NtSystem.h"
#include "NtFeatures.h"
#include "Tls.h"
#include "updraft/lite/Progress.h"
#include "WinComputer.h"
#include "WinScreen.h"
#include "updraft/lite/Host.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::win9x {

// Windows 3.1 to Me (updraft9x.exe) and NT 3.1 to 8.1 (updraftnt.exe): programs through CreateProcess, scripts through COMMAND.COM or, from NT on, cmd.exe.
class Win9xHost : public lite::Host {
public:
    lite::Paths paths() const override { return lite::Paths(lite::Paths::Style::Windows); }
    std::string platform() const override { return UPDRAFT_PLATFORM; }
    void working(const std::string &what) override { m_progress.working(what); NtSystem::yield(); }
    void step(const lite::Step &step) override { m_progress.step(step); }
    void progress(int percent) override { m_progress.progress(percent); NtSystem::yield(); }
    lite::Computer *computer() override { return &m_computer; }
    lite::Screen *screen() override { return &m_screen; }
    std::string program() const override { return programFolder() + "\\" + NtSystem::client(); }
    bool replacesRunning() const override;
    std::string machineName() const override;
    ComputerDetails details() const override;
    std::vector<Volume> volumes() const override;
    bool tellsPeople() const override { return true; }
    bool listsPrograms() const override { return true; }                         // its window does (WinPrograms)
    bool restartsServices() const override { return NtSystem::version() > 0; }
    bool canTell() override { return m_screen.problem(false).empty(); }
    bool tell(const Notice &notice) override;
    std::int64_t uptimeSeconds() const override;
    bool makeFolder(const std::string &path) override;
    std::unique_ptr<lite::Stream> openPrivate(const std::string &path) override;   // for administrators, from Windows 2000 on
    std::string systemVersion() const override;
    std::vector<Listed> list(const std::string &folder) override;
    std::unique_ptr<lite::Stream> openLog(const std::string &path) override;
    std::string realPath(const std::string &folder) const override;
    std::string printed(const std::string &output) const override;       // DOS characters
    std::unique_ptr<lite::Stream> connect(const std::string &server, int port, std::string *why) override;
    std::string refusal(const InstallerSpec &spec, const std::string &extension) const override;
    lite::Charset::Name charset() const override { return lite::Charset::Name::Windows1252; }
    lite::RunResult run(const lite::RunRequest &request) override;
    lite::RunResult runInstalled(const lite::RunRequest &request) override;
    bool tellsHowItEnded(const std::string &) const override { return true; }
    lite::ProxySettings proxies() const override;
    bool secure() const override;
    std::unique_ptr<lite::Stream> fetch(const lite::Address &file, const std::optional<lite::Proxy> &proxy, Answer *answer, std::string *why) override;
    // 3.1 to NT 4 have no https of their own, and XP's is too old for today's servers.
    bool securesItself() const override { return true; }
    std::unique_ptr<lite::Stream> secured(std::unique_ptr<lite::Stream> plain, const std::string &server, std::string *why) override;
    bool checksSigner(const InstallerSpec::Signer &signer, const std::string &extension) const override;
    std::string signerProblem(const std::string &file, const InstallerSpec::Signer &signer) override;

    static std::string programFolder();   // where updraft9x.exe is
    // An administrator runs what the settings say: "" when nobody else can change them, else why not.
    static std::string distrust(const std::string &folder);

protected:
    bool commit(std::FILE *file) override;

private:
    struct Ended { bool started = false, inTime = false; unsigned long code = 0; std::string error; };
    static Ended start(std::string line, const lite::RunRequest &request, bool minimized);
    static lite::RunResult runProgram(const lite::RunRequest &request);
    static std::string commandCom();
    static lite::RunResult runScript(const lite::RunRequest &request);
    static lite::RunResult runCommandScript(const lite::RunRequest &request);   // from NT on
    static lite::RunResult judge(const Ended &e, const lite::RunRequest &request, bool trusted);

    lite::ProgressFile m_progress{*this, programFolder() + "\\progress.ini"};
    lite::Tls m_tls{*this, programFolder()};
    WinComputer m_computer;
    WinScreen m_screen;
};

} // namespace updraft::win9x
