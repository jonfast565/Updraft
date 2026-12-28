// +--------------------------------------------------------------------------------------------------+
// | File:        ConsoleNeeds.h                                                                      |
// | Description: What Updraft Fleet asks of a computer: a system its window runs on, and a desktop   |
// |              to show it.                                                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent/Export.h"
#include "updraft/uds/SystemContext.h"

#include <string>
#include <string_view>

namespace updraft::agent
{

// What Updraft Fleet asks of a computer: a system its window runs on, and a desktop to show it. A computer that has not
// can't get it in any way: this says so before anybody chooses it, and its installers refuse by the same rules
// (`Requires` in installer/updraft-fleet*.uds.in, the conditions of installer/updraft.wxs).
class UPDRAFT_AGENT_EXPORT ConsoleNeeds
{
public:
    static constexpr const char* kWindows = "10.0.17763"; // version 1809, for Qt

    struct Facts
    {
        std::string platform; // "windows-x64"
        std::string version;  // of the system; "" = not known
        std::string library;  // Linux: the C library's version; "" = not known
        bool desktop = false;
    };

    static const char* macOs(); // what this build was made for; "" = it can't say
    static const char* glibc();

    static Facts look(std::string_view platform, const uds::SystemContext& system);
    // "", old-system or no-desktop: words of SoftwareOffer. What isn't known is no pass.
    static std::string lacks(const Facts& facts);

private:
    static std::string windowsVersion(const uds::SystemContext& system);
};

} // namespace updraft::agent
