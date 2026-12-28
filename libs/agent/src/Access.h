// +--------------------------------------------------------------------------------------------------+
// | File:        Access.h                                                                            |
// | Description: The class Access                                                                    |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-28                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/base/Json.h"
#include "updraft/model/SystemItem.h"
#include "updraft/uds/Files.h"

namespace updraft::agent
{

struct Access
{
    using Readers = SystemItem::Readers;

    static constexpr const char* kAdmins = "D:P(A;;FA;;;SY)(A;;FA;;;BA)";
    static constexpr const char* kEveryone = "D:P(A;;FA;;;SY)(A;;FA;;;BA)(A;;GRGX;;;BU)";
#ifdef _WIN32
    static constexpr bool kWindows = true;
#else
    static constexpr bool kWindows = false;
#endif
    static base::Json json(const uds::Files::Rights& r)
    {
        return base::Json().set("mode", r.mode).set("owner", r.owner).set("group", r.group).set("label", r.label);
    }

    static uds::Files::Rights of(const base::Json& o)
    {
        return { int(o["mode"].asInt(-1)), o["owner"].asInt(-1), o["group"].asInt(-1), o["label"].asString() };
    }

    static std::string list(const std::string& sddl)
    {
        const std::size_t at = sddl.find("D:");

        return at == std::string::npos ? "" : sddl.substr(at);
    }

    // The ones a file has, made to fit who may read it. Of a new one: root's, for everyone to read.
    static uds::Files::Rights wanted(Readers who, const base::Json& now);

    static bool fits(Readers who, const base::Json& now);
};

} // namespace updraft::agent
