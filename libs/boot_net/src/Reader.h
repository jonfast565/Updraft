// +--------------------------------------------------------------------------------------------------+
// | File:        Reader.h                                                                            |
// | Description: The reader of a network, one part per step.                                         |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-27                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "DhcpName.h"
#include "updraft/boot_net/BootNetwork.h"

#include <cctype>

namespace updraft::boot_net
{

// The reader of a network, one part per step.
class Reader
{
    using Dhcp = BootNetwork::Dhcp;

public:
    static inline const DhcpName kDhcp[] =
    {
        {
            Dhcp::Dnsmasq,
            "dnsmasq"
        },
        {
            Dhcp::Proxy,
            "proxy"
        },
        {
            Dhcp::None,
            "none"
        }
    };

    static std::string str(const base::Json& v, const std::string& def = {})
    {
        return v.isString() ? v.asString() : def;
    }

public:
    Reader(const base::Json& o, const std::string& prefix, BootNetwork* n, std::string* why)
        : m_o(o),
          m_prefix(prefix),
          m_n(n),
          m_why(why)
    {}

    bool read();

private:
    bool refuse(const std::string& msg)
    {
        if (m_why)
        {
            *m_why = m_prefix + msg;
        }

        return false;
    }

    bool place();

    bool range();

    bool subnet();

    bool services();

    bool ipxe();

    const base::Json& m_o;
    const std::string& m_prefix;
    BootNetwork* m_n;
    std::string* m_why;
};

} // namespace updraft::boot_net
