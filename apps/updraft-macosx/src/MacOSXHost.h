#pragma once
#include "MacOSXComputer.h"
#include "SystemWeb.h"
#include "Tls.h"
#include "updraft/lite/Progress.h"
#include "updraft/lite/Host.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::macosx {

// Mac OS X on PowerPC and Intel: packages through installer, applications from StuffIt archives and disk images, shell scripts
// and AppleScripts. Only calls that Mac OS X 10.4 has.
class MacOSXHost : public lite::Host {
public:
    lite::Paths paths() const override { return lite::Paths(lite::Paths::Style::Posix); }
#ifdef __ppc__
    std::string platform() const override { return "macosx-ppc"; }
#else
    std::string platform() const override { return "macosx-x86"; }   // 32 and 64 bit
#endif
    bool checksSigner(const InstallerSpec::Signer &signer, const std::string &extension) const override;
    std::string signerProblem(const std::string &file, const InstallerSpec::Signer &signer) override;
    void working(const std::string &what) override { m_progress.working(what); }
    void step(const lite::Step &step) override { m_progress.step(step); }
    void progress(int percent) override { m_progress.progress(percent); }
    lite::Computer *computer() override { return &m_computer; }
    std::string program() const override { return programFolder() + "/updraft-client"; }
    std::string machineName() const override;
    ComputerDetails details() const override;
    std::vector<Volume> volumes() const override;
    bool tellsPeople() const override { return true; }
    bool listsPrograms() const override { return true; }   // the window does (MacPrograms)
    bool canTell() override { return !person().empty(); }
    bool tell(const Notice &notice) override;
    std::int64_t uptimeSeconds() const override;
    bool makeFolder(const std::string &path) override;
    bool rename(const std::string &from, const std::string &to) override;
    std::unique_ptr<lite::Stream> openPrivate(const std::string &path) override;
    std::string systemVersion() const override;
    std::vector<Listed> list(const std::string &folder) override;
    std::unique_ptr<lite::Stream> openLog(const std::string &path) override;
    std::string realPath(const std::string &folder) const override;
    std::unique_ptr<lite::Stream> connect(const std::string &server, int port, std::string *why) override;
    std::string refusal(const InstallerSpec &spec, const std::string &extension) const override;
    lite::RunResult run(const lite::RunRequest &request) override;
    lite::RunResult runInstalled(const lite::RunRequest &request) override;
    bool tellsHowItEnded(const std::string &) const override { return true; }
    bool replaces(const std::string &extension) const override;
    lite::ProxySettings proxies() const override;
    bool secure() const override { return true; }
    std::unique_ptr<lite::Stream> fetch(const lite::Address &file, const std::optional<lite::Proxy> &own, Answer *answer, std::string *why) override
    {
        return SystemWeb::fetch(file, own, kPatience, answer, why);
    }
    // Up to 10.8 the system speaks TLS 1.0 only, which today's servers refuse.
    bool securesItself() const override { return true; }
    std::unique_ptr<lite::Stream> secured(std::unique_ptr<lite::Stream> plain, const std::string &server, std::string *why) override;
    lite::Charset::Name charset() const override { return lite::Charset::Name::MacRoman; }

    // Runs a program of this Mac to its end or to the time limit, in a clean environment and without input.
    static lite::RunResult execute(std::vector<std::string> line, const std::string &folder, int timeoutSeconds, const std::string &output = {});
    static std::vector<std::string> packageLine(const std::string &package) { return {"/usr/sbin/installer", "-pkg", package, "-target", "/"}; }

    static std::string programFolder();   // where updraft-client is
    // Run by root, the settings decide what root runs: "" when only root can change them, else why not.
    static std::string distrust(const std::string &folder);

protected:
    bool commit(std::FILE *file) override;

private:
    static std::string person();                                          // who is at the screen, "" = nobody
    static std::vector<std::string> commandLine(const lite::RunRequest &request);
    [[noreturn]] static void become(char *const *argv, const char *folder, int output);
    static lite::RunResult wait(int child, int seconds);

    lite::ProgressFile m_progress{*this, programFolder() + "/progress.ini"};
    lite::Tls m_tls{*this, programFolder()};
    MacOSXComputer m_computer;
};

} // namespace updraft::macosx
