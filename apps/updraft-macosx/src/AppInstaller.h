// +--------------------------------------------------------------------------------------------------+
// | File:        AppInstaller.h                                                                      |
// | Description: Installs what is in a StuffIt archive or on a disk image: a package with the        |
// |              system's installer, an application or a folder with one by putting it into the      |
// |              Applications folder.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "MacOSXHost.h"
#include "updraft/legacy/Payload.h"

#include <string>
#include <vector>

namespace updraft::macosx
{

// Installs what is in a StuffIt archive or on a disk image: a package with the system's installer, an application or a
// folder with one by putting it into the Applications folder. What was there before is kept until the next time.
class AppInstaller
{
public:
    AppInstaller(MacOSXHost& host, const legacy::RunRequest& request);

    static bool takes(const std::string& extension) { return extension == ".sit" || extension == ".dmg"; }

    legacy::RunResult install();

private:
    legacy::RunResult fromArchive();
    legacy::RunResult fromImage();
    // Installs the right one of what is in `folder`, `copied` when it is ours to move.
    legacy::RunResult choose(const std::string& folder, bool copied);
    std::string place(const std::string& name) const; // from m_area into the Applications folder; "" or why not
    std::string signedBy(const legacy::Payload::Item& item,
                         const std::string& path) const; // "" when nobody is asked for, or it is right
    bool leaveImage() const;

    legacy::RunResult start(const std::vector<std::string>& line) const
    {
        return MacOSXHost::execute(line, m_request.folder, m_request.timeoutSeconds);
    }

    static legacy::RunResult failed(std::string why)
    {
        return { legacy::RunResult::End::NotStarted, -1, std::move(why) };
    }

    static bool well(const legacy::RunResult& r) { return r.end == legacy::RunResult::End::Exited && r.exitCode == 0; }

    MacOSXHost& m_host;
    const legacy::RunRequest& m_request;
    std::string m_area;
    std::string m_image;
    std::string m_replaced;
    std::string m_applications;
};

} // namespace updraft::macosx
