#include "updraft/machine_care/MacFirewall.h"

#include "FirewallText.h"
#include "updraft/base/Text.h"
#include "updraft/machine_care/Listener.h"
#include "updraft/machine_facts/MacPreferences.h"
#include "updraft/machine_facts/PostureParser.h"

namespace updraft::agent
{

using base::Json;
using base::Text;
using Is = SystemState::Is;

namespace
{

constexpr const char* kMac = "/usr/libexec/ApplicationFirewall/socketfilterfw";

}

SystemPart::Seen MacFirewall::look(const SystemItem&)
{
    const auto prompt = [](const auto& o)
    {
        return o.exitCode == 0 ? PostureParser::macFirewall(o.output) : PostureFact::unknown("failed");
    };

    const PostureFact fact = PostureCollector::run(m_host.exec(), kMac, { "--getglobalstate" }, prompt);

    if (!fact.known())
    {
        return { { Is::Unknown, fact.reason }, {} };
    }

    const bool on = fact.value.asString() == "on";
    const Json now = Json().set("on", on);

    if (on)
    {
        return { { Is::InPlace, "" }, now };
    }

    MacPreferences profiles(m_host);
    if (profiles.managed("com.apple.security.firewall", "EnableFirewall"))
    {
        return { { Is::Elsewhere, "managed" }, now };
    }

    const std::string cut = cutOff();

    return { cut.empty() ? SystemState{ Is::Differs, "" } : SystemState{ Is::Failed, cut }, now };
}

// What comes with macOS is let in while it is switched on in Sharing, unless everything is shut. Our own servers have
// to be on the list.
std::string MacFirewall::cutOff() const
{
    const auto listening = m_host.exec()("/usr/sbin/lsof", { "-nP", "-iTCP", "-sTCP:LISTEN", "-F", "pcn" });
    const auto all = m_host.ask(kMac, { "--getblockall" });

    if (!listening.started || listening.timedOut || listening.cancelled || !all)
    {
        return "listeners-unknown"; // lsof: 1 when nobody listens
    }

    const bool shut = !Text::contains(Text::lower(*all), "disabled");

    const auto lets = [&](const Listener& l)
    {
        if (shut)
        {
            return false;
        }

        if (!Text::lower(l.program).starts_with("updraft"))
        {
            return true;
        }

        const std::string path =
            Text::trimmed(m_host.ask("/bin/ps", { "-p", std::to_string(l.pid), "-o", "comm=" }).value_or(""));

        return path.starts_with('/') &&
               Text::contains(m_host.ask(kMac, { "--getappblocked", path }).value_or(""), "permitted");
    };

    return FirewallText::firstShutOut(Listener::fromLsof(listening.output), {}, lets);
}

SystemPart::Done MacFirewall::setTo(bool on) const
{
    const std::string why = m_host.tell(kMac, { "--setglobalstate", on ? "on" : "off" });

    return { why.empty(), why };
}

SystemPart::Done MacFirewall::apply(const SystemItem&, const Json&)
{
    return setTo(true);
}

SystemPart::Done MacFirewall::restore(const SystemItem&, const Json& before)
{
    return setTo(before["on"].asBool());
}

} // namespace updraft::agent
