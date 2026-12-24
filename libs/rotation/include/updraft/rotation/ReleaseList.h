#pragma once
#include "updraft/base/Result.h"
#include "updraft/publish/PolicyPublisher.h"
#include "updraft/rotation/Export.h"

#include <string>
#include <vector>

namespace updraft::rotation {

// Every published release: those in the update folder, and those of the GitHub repositories. Blocks.
class UPDRAFT_ROTATION_EXPORT ReleaseList {
public:
    struct Entry { std::string manifest, signature; };   // as published, nothing checked
    static base::Result<std::vector<Entry>> all(const publish::Destination &to, const std::vector<std::string> &repos, const std::string &token);

private:
    static base::Result<std::vector<Entry>> inFolder(const std::string &root);
};

} // namespace updraft::rotation
