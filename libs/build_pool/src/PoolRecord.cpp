#include "updraft/build_pool/PoolRecord.h"

#include "updraft/base/Json.h"
#include "updraft/build_pool/PoolSettings.h"

#include <algorithm>

namespace updraft::build_pool
{

using base::Json;

Json PoolRecord::write(const BuildVm& vm)
{
    Json out;

    out.set("pool", vm.pool).set("name", vm.name).set("id", vm.id).set("stage", BuildVm::stageName(vm.stage));
    out.set("since", base::Time::toIso(vm.since, true)).set("runner", double(vm.runner)).set("joined", vm.joined);
    out.set("handed", vm.handed)
        .set("runner_off", vm.runnerOff)
        .set("vm_off", vm.vmOff)
        .set("force", vm.force)
        .set("with", vm.with.toJson());

    return out;
}

Json PoolRecord::write(const PoolState& state)
{
    Json out;

    out.set("paused", state.paused).set("stopped", state.stopped).set("failed_in_row", double(state.failedInRow));
    out.set("away", double(state.away));
    out.set("done", double(state.done)).set("failed", double(state.failed)).set("last_failure", state.lastFailure);
    out.set("failed_at", base::Time::toIso(state.failedAt, true));

    return out;
}

std::optional<BuildVm> PoolRecord::readVm(const Json& json)
{
    BuildVm vm;
    vm.pool = json["pool"].asString();
    vm.name = json["name"].asString();
    vm.id = json["id"].asString();
    const auto since = base::Time::parseIso(json["since"].asString());

    if (!BuildVm::isName(vm.name) || !vm.name.starts_with("build-" + vm.pool + "-") || !since ||
        !BuildVm::stageFrom(json["stage"].asString(), &vm.stage))
    {
        return std::nullopt;
    }

    std::string why;
    auto with = PoolSettings::read(json["with"], &why);

    if (!with)
    {
        return std::nullopt;
    }

    vm.with = std::move(*with);
    vm.since = *since;
    vm.runner = json["runner"].asInt();
    vm.joined = json["joined"].asBool(false);
    vm.handed = json["handed"].asBool(false);
    vm.runnerOff = json["runner_off"].asBool(false);
    vm.vmOff = json["vm_off"].asBool(false);
    vm.force = json["force"].asBool(false);

    return vm;
}

PoolState PoolRecord::readState(const Json& json)
{
    PoolState state;
    state.paused = json["paused"].asBool(false);
    state.stopped = json["stopped"].asString();
    state.failedInRow = int(std::clamp<std::int64_t>(json["failed_in_row"].asInt(), 0, 1000000));
    state.away = int(std::clamp<std::int64_t>(json["away"].asInt(), 0, 1000000));
    state.done = json["done"].asInt();
    state.failed = json["failed"].asInt();
    state.lastFailure = json["last_failure"].asString();
    state.failedAt = base::Time::parseIso(json["failed_at"].asString()).value_or(base::TimePoint{});

    return state;
}

std::string PoolRecord::toJson() const
{
    Json list = Json::Array{};

    for (const BuildVm& vm : vms)
    {
        list.push(write(vm));
    }

    Json states = Json::Object{};

    for (const auto& [name, state] : pools)
    {
        states.set(name, write(state));
    }

    return Json().set("vms", std::move(list)).set("pools", std::move(states)).dump();
}

std::optional<PoolRecord> PoolRecord::fromJson(std::string_view text)
{
    const auto json = Json::parse(text);

    if (!json || !(*json)["vms"].isArray() || !(*json)["pools"].isObject())
    {
        return std::nullopt;
    }

    PoolRecord out;

    for (const Json& one : (*json)["vms"].array())
    {
        auto vm = readVm(one);

        if (!vm || out.find(vm->name))
        {
            return std::nullopt;
        }

        out.vms.push_back(std::move(*vm));
    }

    for (const auto& [name, state] : (*json)["pools"].object())
    {
        if (!PoolSettings::validName(name))
        {
            return std::nullopt;
        }

        out.pools.emplace(name, readState(state));
    }

    return out;
}

BuildVm* PoolRecord::find(const std::string& name)
{
    const auto it = std::ranges::find(vms, name, &BuildVm::name);

    return it == vms.end() ? nullptr : &*it;
}

int PoolRecord::countIn(const std::string& pool) const
{
    const auto there = [&](const BuildVm& vm)
    {
        return vm.pool == pool && !vm.vmOff;
    };

    return int(std::ranges::count_if(vms, there));
}

} // namespace updraft::build_pool
