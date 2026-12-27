// +--------------------------------------------------------------------------------------------------+
// | File:        ReleaseJoin.h                                                                       |
// | Description: One version made in several rounds, one computer at a time: the Mac's package       |
// |              today, the one for Windows tomorrow.                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/base/Result.h"
#include "updraft/publish/BuiltManifest.h"
#include "updraft/publish/Export.h"

#include <map>
#include <string>
#include <string_view>

namespace updraft::publish
{

// One version made in several rounds, one computer at a time: the Mac's package today, the one for Windows tomorrow.
// What is published already never changes, because a machine that has it would not look again.
class UPDRAFT_PUBLISH_EXPORT ReleaseJoin
{
public:
    // The release that is there (its manifest, signed with the same key) with what `built` has for other systems,
    // signed again.
    static base::Result<BuiltManifest> add(const std::string& there, const std::string& signature, BuiltManifest built,
                                           std::string_view secretKey);
    // "" when `next` is the release `there` says, for all its systems as they were and perhaps for more.
    static std::string problem(const std::string& there, const std::string& next);

private:
    static std::string named(const base::Json& m);
    static std::map<std::string, std::string> systems(const base::Json& m);
};

} // namespace updraft::publish
