#pragma once
#include "updraft/lite/Host.h"

#include <memory>
#include <string>
#include <vector>

namespace updraft::win9x {

// Windows 95 to 7: programs through CreateProcess, scripts through COMMAND.COM or, from NT on, cmd.exe.
class Win9xHost : public lite::Host {
public:
    lite::Paths paths() const override { return lite::Paths(lite::Paths::Style::Windows); }
    std::string platform() const override { return "windows9x-x86"; }
    std::string machineName() const override;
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

    static std::string programFolder();   // where updraft9x.exe is
    // An administrator runs what the settings say: "" when nobody else can change them, else why not.
    static std::string distrust(const std::string &folder);

protected:
    bool commit(std::FILE *file) override;

private:
    struct Ended { bool started = false, inTime = false; unsigned long code = 0; std::string error; };
    static Ended start(std::string line, const lite::RunRequest &request, bool minimized);
    static lite::RunResult runProgram(const lite::RunRequest &request);
    static lite::RunResult runScript(const lite::RunRequest &request);
    static lite::RunResult runCommandScript(const lite::RunRequest &request);   // from NT on
    static lite::RunResult judge(const Ended &e, const lite::RunRequest &request, bool trusted);
};

} // namespace updraft::win9x
