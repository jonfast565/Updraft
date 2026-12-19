#pragma once
#include "updraft/base/Export.h"

#include <string>
#include <string_view>

namespace updraft::base {

// MD5 and SHA-1, only because file formats demand them (dpkg's md5sums, rpm's header digests). They prove nothing
// about who made a file: signatures and the manifest's SHA-256 do that.
class UPDRAFT_BASE_EXPORT LegacyDigest {
public:
    static std::string md5(std::string_view data);    // raw 16 bytes
    static std::string sha1(std::string_view data);   // raw 20 bytes
};

} // namespace updraft::base
