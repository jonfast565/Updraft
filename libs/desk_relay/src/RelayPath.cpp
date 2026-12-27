#include "updraft/desk_relay/RelayPath.h"

#include "updraft/fleet/DesktopGrant.h"

#include <cstdlib>

namespace updraft::desk_relay
{

std::optional<RelayPath> RelayPath::parse(std::string_view target)
{
    static constexpr std::string_view kMark = "/v1/desk/";
    const std::size_t at = target.rfind(kMark);

    if (at == std::string_view::npos)
    {
        return std::nullopt;
    }

    const std::string_view rest = target.substr(at + kMark.size());
    const std::string_view session = rest.substr(0, 32);
    const std::string_view role = rest.substr(session.size());

    if (!fleet::DesktopGrant::validSession(session) || (role != "/agent" && role != "/viewer"))
    {
        return std::nullopt;
    }

    return RelayPath{ std::string(session), role == "/agent" };
}

} // namespace updraft::desk_relay
