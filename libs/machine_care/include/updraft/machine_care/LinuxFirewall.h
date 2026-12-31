// +--------------------------------------------------------------------------------------------------+
// | File:        LinuxFirewall.h                                                                     |
// | Description: On Linux, turns firewalld or ufw on and puts it back, unless that would cut off     |
// |              what it must let in.                                                                |
// | Author:      Jonathan Fast                                                                       |
// | Modified:    2026-12-30                                                                          |
// +--------------------------------------------------------------------------------------------------+
#pragma once
#include "updraft/machine_care/Export.h"
#include "updraft/machine_care/Listener.h"
#include "updraft/machine_facts/SystemHost.h"

#include <functional>
#include <string>
#include <vector>

namespace updraft::agent
{

class UPDRAFT_MACHINE_CARE_EXPORT LinuxFirewall : public SystemPart
{
public:
    LinuxFirewall(SystemHost host, std::vector<std::string> ours)
        : m_host(std::move(host)),
          m_ours(std::move(ours))
    {}

    Seen look(const SystemItem&) override;
    Done apply(const SystemItem&, const base::Json& now) override;
    Done restore(const SystemItem&, const base::Json& before) override;
    static bool ufwLets(const std::string& rules, const std::function<std::string(const std::string&)>& app,
                        const Listener& l); // rules: ufw show added

private:
    static bool listed(const std::string& ports, const Listener& l);
    static std::string field(const std::string& text, const std::string& name);

    std::string tool() const; // "firewalld", "ufw" or ""
    std::string cutOff(const std::string& tool) const;
    std::string setTo(const std::string& tool, bool on) const;
    std::function<bool(const Listener&)> ufw() const;
    std::function<bool(const Listener&)> firewalld() const;
    SystemHost m_host;
    std::vector<std::string> m_ours;
};

} // namespace updraft::agent
