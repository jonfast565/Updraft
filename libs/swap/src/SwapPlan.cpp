#include "updraft/swap/SwapPlan.h"

#include "Read.h"

namespace updraft::selfswap
{

using base::Json;

Json SwapPlan::systemToJson(const uds::SystemContext& s)
{
    Json object = Json::Object{};

    for (const auto& f : uds::SystemContext::fields())
    {
        object.set(f.name, s.*f.member);
    }

    return object;
}

// A state file written before appDirAdmin / appDirUser were saved leaves them empty, as the helper used to see them.
uds::SystemContext SwapPlan::systemFromJson(const Json& o)
{
    uds::SystemContext context;

    for (const auto& f : uds::SystemContext::fields())
    {
        context.*f.member = Read::str(o[f.name]);
    }

    return context;
}

Json SwapPlan::toJson() const
{
    Json json;

    json.set("product", product)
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

    if (!installer.empty())
    {
        json.set("installer", installer).set("format", format).set("previous", previous).set("busyMs", busyMs);
    }

    if (system)
    {
        json.set("system", systemToJson(*system));
    }

    return json;
}

std::optional<SwapPlan> SwapPlan::fromJson(const Json& o, std::string* err)
{
    SwapPlan plan;
    plan.product = Read::str(o["product"]);
    plan.package = Read::str(o["package"]);
    plan.instDir = Read::str(o["instDir"]);
    plan.from = Read::str(o["from"]);
    plan.to = Read::str(o["to"]);
    plan.mode = Read::str(o["mode"], "upgrade");
    plan.agentPid = Read::toInteger(o["agentPid"]);
    plan.restartCommand = Read::strings(o["restartCommand"]);
    plan.stopCommand = Read::strings(o["stopCommand"]);
    plan.waitExitMs = Read::toInt(o["waitExitMs"], plan.waitExitMs);
    plan.confirmTimeoutMs = Read::toInt(o["confirmTimeoutMs"], plan.confirmTimeoutMs);
    plan.allowForeignTarget = o["allowForeignTarget"].asBool();
    plan.sha256 = Read::str(o["sha256"]);

    plan.installer = Read::str(o["installer"]);
    plan.format = Read::str(o["format"]) == "deb" ? "deb" : "msi";
    plan.previous = Read::str(o["previous"]);
    plan.busyMs = Read::toInt(o["busyMs"], plan.busyMs);

    if (o.contains("system"))
    {
        plan.system = systemFromJson(o["system"]);
    }

    if (plan.product.empty() || plan.package.empty() || plan.to.empty())
    {
        // instDir may be empty: the script's InstallDir
        if (err)
        {
            *err = "swap plan is incomplete (product, package and to are required)";
        }

        return std::nullopt;
    }

    return plan;
}

} // namespace updraft::selfswap
