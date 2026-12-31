// +--------------------------------------------------------------------------------------------------+
// | File:        AppImage.h                                                                          |
// | Description: Installs the one application on a Mac disk image by copying it into the             |
// |              applications folder.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_run/Export.h"
#include "updraft/agent_run/ExternalInstaller.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/mac_apps/DiskImage.h"

#include <string>
#include <vector>

namespace updraft::agent
{

// Installs the one application on a Mac disk image by copying it into the applications folder. No program from the
// image runs, and the copy is checked (signature, team, notarization) before it takes the place of an earlier version,
// in one step.
class UPDRAFT_AGENT_RUN_EXPORT AppImage
{
public:
    // `image` was just compared with the signed manifest.
    AppImage(const InstallerSpec& spec, std::string image, const ExternalInstaller::Host& host);
    ExternalResult install();

    // Takes an application out of the applications folder, into `area` (private, on the same disk): gone() then deletes
    // it, and until then back() undoes it. Nothing else than what was installed goes: the identifier has to be the
    // same.
    struct UPDRAFT_AGENT_RUN_EXPORT Placed
    {
        std::string application;
        std::string identifier;
        std::string area;
        ExternalResult away() const; // ok when it is not there any more, or never was
        bool back() const;
        void gone() const;
    };

    // The bundle identifier of an application; "" when it has none that can be read.
    static std::string identifier(const std::string& app);

private:
    std::string copyFrom(const std::string& image); // to m_staged; "" or why not, like the ones below
    std::string verify() const;
    ExternalResult place();
    ExternalResult exchange(const std::string& to); // for an earlier version of the same application
    void putAside(const std::string& old) const;
    base::Process::Options limits() const;

    void say(const std::string& line) const
    {
        if (m_host.line)
        {
            m_host.line(line);
        }
    }

    static bool tidy(const std::string& tree);
    static ExternalResult failed(std::string why);

    const InstallerSpec& m_spec;
    const ExternalInstaller::Host& m_host;
    std::string m_image;
    std::string m_area;
    std::string m_name;
    std::string m_staged;
    mac_apps::DiskImage m_disk; // opened inside m_area
};

} // namespace updraft::agent
