#pragma once
#include "updraft/base/Result.h"
#include "updraft/publish/Export.h"
#include "updraft/publish/ManifestBuilder.h"

#include <string>
#include <string_view>

namespace updraft::publish
{

// One version made in several rounds, one computer at a time: the Mac's package today, the one for Windows tomorrow. What is published
// already never changes, because a machine that has it would not look again.
class UPDRAFT_PUBLISH_EXPORT ReleaseJoin
{
public:
    // The release that is there (its manifest, signed with the same key) with what `built` has for other systems, signed again.
    static base::Result<BuiltManifest> add(const std::string& there, const std::string& signature, BuiltManifest built,
                                           std::string_view secretKey);
    // "" when `next` is the release `there` says, for all its systems as they were and perhaps for more.
    static std::string problem(const std::string& there, const std::string& next);
};

} // namespace updraft::publish
