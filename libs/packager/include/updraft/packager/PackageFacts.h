// +--------------------------------------------------------------------------------------------------+
// | File:        PackageFacts.h                                                                      |
// | Description: What a Mac installer package says about itself, read with the system's own xar.     |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/XmlElement.h"
// What a Mac installer package says about itself, read with the system's own xar.

#include "updraft/packager/Export.h"

#include <string>
#include <string_view>

namespace updraft::packager
{

class UPDRAFT_PACKAGER_EXPORT PackageFacts
{
public:
    std::string name;
    std::string version;

    static PackageFacts read(const std::string& pkg);
    static PackageFacts parse(std::string_view distribution, std::string_view packageInfo); // either may be empty

private:
    static std::string attribute(const base::XmlElement& e, const char* name);
};

} // namespace updraft::packager
