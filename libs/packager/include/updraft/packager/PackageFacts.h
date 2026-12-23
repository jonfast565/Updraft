#pragma once
// What a Mac installer package says about itself, read with the system's own xar.

#include "updraft/packager/Export.h"

#include <string>
#include <string_view>

namespace updraft::packager {

class UPDRAFT_PACKAGER_EXPORT PackageFacts {
public:
    std::string name, version;

    static PackageFacts read(const std::string &pkg);
    static PackageFacts parse(std::string_view distribution, std::string_view packageInfo);   // either may be empty
};

} // namespace updraft::packager
