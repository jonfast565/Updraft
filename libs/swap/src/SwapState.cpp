#include "updraft/swap/SwapState.h"

#include "Read.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"

namespace updraft::selfswap
{

using base::Json;

Json SwapState::toJson() const
{
    Json json;

    json.set("phase", Phases::name(phase))
        .set("helperPid", helperPid)
        .set("error", error)
        .set("installLog", InstallLogEntry::toJson(installLog))
        .set("warnings", Read::array(warnings));
    return json;
}

SwapState SwapState::fromJson(const Json& o)
{
    SwapState state;
    state.phase = Phases::parse(Read::str(o["phase"])).value_or(Phase::Failed);
    state.helperPid = Read::toInteger(o["helperPid"]);
    state.error = Read::str(o["error"]);
    state.installLog =
        InstallLogEntry::fromJsonArray(o["installLog"].isArray() ? o["installLog"] : Json(Json::Array{}));
    state.warnings = Read::strings(o["warnings"]);

    return state;
}

} // namespace updraft::selfswap
