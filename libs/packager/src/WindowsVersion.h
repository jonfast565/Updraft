// +--------------------------------------------------------------------------------------------------+
// | File:        WindowsVersion.h                                                                    |
// | Description: The name, version and company that a Windows program says of itself in its          |
// |              resources.                                                                          |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
// The version information a Windows program carries in its resources.

#include "WindowsResources.h"

#include <string>
#include <string_view>

namespace updraft::packager
{

class WindowsVersion
{
public:
    std::string name;
    std::string version;
    std::string company;

    static WindowsVersion read(const WindowsResources& resources);

private:
    void parse(std::string_view block);
    static std::string text(std::string_view block, std::u16string_view key);
};

} // namespace updraft::packager
