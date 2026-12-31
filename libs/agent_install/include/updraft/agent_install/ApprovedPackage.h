// +--------------------------------------------------------------------------------------------------+
// | File:        ApprovedPackage.h                                                                   |
// | Description: Finds what the approved release of one version has for one platform.                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_install/Export.h"
#include "updraft/base/Result.h"
#include "updraft/github/Release.h"
#include "updraft/github/ReleaseSource.h"
#include "updraft/github/RepoRef.h"
#include "updraft/model/Artifact.h"

#include <functional>
#include <string>

namespace updraft::agent
{

// Finds what the approved release of one version has for one platform. An update of the agent needs that of the version
// that is installed, too, to be able to go back.
class UPDRAFT_AGENT_INSTALL_EXPORT ApprovedPackage
{
public:
    struct Wanted
    {
        std::string product;
        RepoRef repo;
        std::string tag;
        std::string version;
        std::string platform;
    };

    struct Found
    {
        ReleaseAsset asset;
        Artifact artifact;
    };

    using Verify = std::function<std::string(const std::string& bytes, const std::string& signature)>; // "" = good
    using Done = std::function<void(base::Result<Found>)>;

    ApprovedPackage(ReleaseSource& source, Verify verify)
        : m_source(source),
          m_verify(std::move(verify))
    {}

    void find(const Wanted& wanted, const Done& done) const;

private:
    void onRelease(const Wanted& wanted, const Release& release, const Done& done) const;
    base::Result<Found> read(const Wanted& wanted, const Release& release, const std::string& manifest,
                             const std::string& signature) const;
    ReleaseSource& m_source;
    Verify m_verify;
};

} // namespace updraft::agent
