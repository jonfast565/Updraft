#include "updraft/swap/SwapState.h"

#include "Read.h"
#include "updraft/swap/Phase.h"
#include "updraft/swap/Phases.h"

namespace updraft::selfswap
{

using base::Json;

Json SwapState::toJson() const
{
    Json o;
    o.set("phase", Phases::name(phase))
        .set("helperPid", helperPid)
        .set("error", error)
        .set("installLog", InstallLogEntry::toJson(installLog))
        .set("warnings", Read::array(warnings));
    return o;
}

SwapState SwapState::fromJson(const Json& o)
{
    SwapState s;
    s.phase = Phases::parse(Read::str(o["phase"])).value_or(Phase::Failed);
    s.helperPid = Read::toInteger(o["helperPid"]);
    s.error = Read::str(o["error"]);
    s.installLog = InstallLogEntry::fromJsonArray(o["installLog"].isArray() ? o["installLog"] : Json(Json::Array{}));
    s.warnings = Read::strings(o["warnings"]);
    return s;
}

} // namespace updraft::selfswap
