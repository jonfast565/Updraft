#pragma once
#include "updraft/lite/Host.h"

#include <functional>
#include <memory>
#include <string>

namespace updraft::macos9 {

// Mac OS 9 on PowerPC: applications in StuffIt archives, installers published as MacBinary, and AppleScripts published as text.
class Mac9Host : public lite::Host {
public:
    lite::Paths paths() const override { return lite::Paths(lite::Paths::Style::Classic); }
    std::string platform() const override { return "macos9-ppc"; }
    std::string machineName() const override;
    base::TimePoint now() const override;
    std::int64_t uptimeSeconds() const override;
    std::string systemVersion() const override;
    bool makeFolder(const std::string &path) override;
    std::unique_ptr<lite::Stream> open(const std::string &path, bool write) override;
    std::vector<Listed> list(const std::string &folder) override;
    std::string realPath(const std::string &folder) const override;
    bool remove(const std::string &path) override;
    bool rename(const std::string &from, const std::string &to) override;
    std::unique_ptr<lite::Stream> connect(const std::string &server, int port, std::string *why) override;
    std::string refusal(const InstallerSpec &spec, const std::string &extension) const override;
    lite::RunResult run(const lite::RunRequest &request) override;

    lite::Charset::Name charset() const override { return lite::Charset::Name::MacRoman; }
    void working(const std::string &what) override { if (onWorking) onWorking(what); }
    std::function<void(const std::string &)> onWorking;   // the window shows it; "" = still the same

    static std::string programFolder();   // where the application is
    static void useLocalTime();           // makes localtime() this Mac's; call it once, first

private:
    static long secondsFromGmt();         // this Mac's clock minus GMT
};

} // namespace updraft::macos9
