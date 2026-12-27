#include "updraft/swap/SwapPlan.h"

#include "Read.h"

namespace updraft::selfswap
{

using base::Json;

Json SwapPlan::systemToJson(const uds::SystemContext& s)
{
    Json o = Json::Object{};

    for (const auto& f : uds::SystemContext::fields())
    {
        o.set(f.name, s.*f.member);
    }

    return o;
}

// A state file written before appDirAdmin / appDirUser were saved leaves them empty, as the helper used to see them.
uds::SystemContext SwapPlan::systemFromJson(const Json& o)
{
    uds::SystemContext s;

    for (const auto& f : uds::SystemContext::fields())
    {
        s.*f.member = Read::str(o[f.name]);
    }

    return s;
}

Json SwapPlan::toJson() const
{
    Json o;
    o.set("product", product)
        .set("package", package)
        .set("instDir", instDir)
        .set("from", from)
        .set("to", to)
        .set("mode", mode)
        .set("agentPid", agentPid)
        .set("restartCommand", Read::array(restartCommand))
        .set("stopCommand", Read::array(stopCommand))
        .set("waitExitMs", waitExitMs)
        .set("confirmTimeoutMs", confirmTimeoutMs)
        .set("allowForeignTarget", allowForeignTarget)
        .set("sha256", sha256);

    if (system)
    {
        o.set("system", systemToJson(*system));
    }

    return o;
}

std::optional<SwapPlan> SwapPlan::fromJson(const Json& o, std::string* err)
{
    SwapPlan p;
    p.product = Read::str(o["product"]);
    p.package = Read::str(o["package"]);
    p.instDir = Read::str(o["instDir"]);
    p.from = Read::str(o["from"]);
    p.to = Read::str(o["to"]);
    p.mode = Read::str(o["mode"], "upgrade");
    p.agentPid = Read::toInteger(o["agentPid"]);
    p.restartCommand = Read::strings(o["restartCommand"]);
    p.stopCommand = Read::strings(o["stopCommand"]);
    p.waitExitMs = Read::toInt(o["waitExitMs"], p.waitExitMs);
    p.confirmTimeoutMs = Read::toInt(o["confirmTimeoutMs"], p.confirmTimeoutMs);
    p.allowForeignTarget = o["allowForeignTarget"].asBool();
    p.sha256 = Read::str(o["sha256"]);

    if (o.contains("system"))
    {
        p.system = systemFromJson(o["system"]);
    }

    if (p.product.empty() || p.package.empty() || p.to.empty())
    {
        // instDir may be empty: the script's InstallDir
        if (err)
        {
            *err = "swap plan is incomplete (product, package and to are required)";
        }

        return std::nullopt;
    }

    return p;
}

} // namespace updraft::selfswap
