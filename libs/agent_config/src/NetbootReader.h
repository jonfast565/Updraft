// +--------------------------------------------------------------------------------------------------+
// | File:        NetbootReader.h                                                                     |
// | Description: The reader of the "netboot" object, one part per step.                              |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/agent_config/NetbootConfig.h"
#include "updraft/base/Fs.h"

#include <cctype>

namespace updraft::agent
{

// The reader of the "netboot" object, one part per step.
class NetbootReader
{
public:
    static bool refuse(std::string* why, const std::string& msg)
    {
        if (why)
        {
            *why = msg;
        }

        return false;
    }

    static std::string str(const base::Json& v, const std::string& def = {})
    {
        return v.isString() ? v.asString() : def;
    }

public:
    NetbootReader(const base::Json& o, NetbootConfig* c, std::string* why)
        : m_o(o),
          m_c(c),
          m_why(why)
    {}

    bool read();

private:
    bool network();

    // The helper's own file says what the network is: a second word here could only disagree with it.
    bool nothingOfTheHelpers();

    bool services()
    {
        m_c->dnsmasq = str(m_o["dnsmasq"]);
        m_c->reportClients = m_o["report_clients"].isBool() && m_o["report_clients"].asBool();
        return m_c->dnsmasq.empty() || base::Fs::isAbsolute(m_c->dnsmasq) ||
               refuse(m_why, "netboot.dnsmasq must be an absolute path");
    }

    bool agent();

    bool windows();

    static bool file(const base::Json& f, fleet::FileRef* out);

    const base::Json& m_o;
    NetbootConfig* m_c;
    std::string* m_why;
};

} // namespace updraft::agent
