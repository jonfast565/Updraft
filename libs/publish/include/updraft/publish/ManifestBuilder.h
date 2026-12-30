// +--------------------------------------------------------------------------------------------------+
// | File:        ManifestBuilder.h                                                                   |
// | Description: Reads each package's header, hashes it, and emits a signed manifest.json that the   |
// |              agent's parser accepts (the result is round-tripped through Manifest::fromJson      |
// |              before being returned).                                                             |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Error.h"
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/publish/BuiltManifest.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/ExternalInput.h"
#include "updraft/publish/ManifestInput.h"

#include <set>
#include <string>

namespace updraft::publish
{

// Reads each package's header, hashes it, and emits a signed manifest.json that the agent's parser accepts
// (the result is round-tripped through Manifest::fromJson before being returned).
class UPDRAFT_PUBLISH_EXPORT ManifestBuilder
{
public:
    static base::Result<BuiltManifest> build(const ManifestInput& in, std::string_view secretKey);

private:
    ManifestBuilder(const ManifestInput& in)
        : m_in(in)
    {}

    std::string addPackage(const std::string& path); // "" or why it was refused
    std::string addWindowsInstaller(const std::string& platform, const std::string& path);
    std::string addLinuxInstaller(const std::string& platform, const std::string& path);
    std::string addFile(const std::string& platform, const std::string& path);
    std::string addExternal(const ExternalInput& e);
    std::string addDelta(const std::string& fromVersion, const std::string& path);
    std::string claimName(const std::string& path, std::string* name); // the file name, unless already used
    std::string unreadable(const std::string& path);                   // an Io refusal
    base::Json document() const;

    const ManifestInput& m_in;
    BuiltManifest m_out;
    base::Json::Array m_artifacts;
    std::set<std::string> m_platforms;
    std::set<std::string> m_assets;
    base::Error::Kind m_kind = base::Error::Kind::Parse; // of the last refusal
};

} // namespace updraft::publish
