#pragma once
#include "MacOSXHost.h"
#include "updraft/lite/Payload.h"

#include <string>
#include <vector>

namespace updraft::macosx {

// Installs what is in a StuffIt archive or on a disk image: a package with the system's installer, an application or a folder
// with one by putting it into the Applications folder. What was there before is kept until the next time.
class AppInstaller {
public:
    AppInstaller(MacOSXHost &host, const lite::RunRequest &request);
    static bool takes(const std::string &extension) { return extension == ".sit" || extension == ".dmg"; }
    lite::RunResult install();

private:
    lite::RunResult fromArchive();
    lite::RunResult fromImage();
    // Installs the right one of what is in `folder`, `copied` when it is ours to move.
    lite::RunResult choose(const std::string &folder, bool copied);
    std::string place(const std::string &name) const;   // from m_area into the Applications folder; "" or why not
    std::string signedBy(const lite::Payload::Item &item, const std::string &path) const;   // "" when nobody is asked for, or it is right
    bool leaveImage() const;
    lite::RunResult start(const std::vector<std::string> &line) const { return MacOSXHost::execute(line, m_request.folder, m_request.timeoutSeconds); }
    static lite::RunResult failed(std::string why) { return {lite::RunResult::End::NotStarted, -1, std::move(why)}; }
    static bool well(const lite::RunResult &r) { return r.end == lite::RunResult::End::Exited && r.exitCode == 0; }

    MacOSXHost &m_host;
    const lite::RunRequest &m_request;
    std::string m_area, m_image, m_replaced, m_applications;
};

} // namespace updraft::macosx
