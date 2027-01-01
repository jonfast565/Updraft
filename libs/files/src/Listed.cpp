#include "updraft/files/Listed.h"

#include "updraft/files/Names.h"

#include <algorithm>

namespace updraft::files
{

using base::Json;

Listed Listed::of(const FileBook::Row& row, const std::string& account)
{
    Listed out;
    out.number = row.op.number;
    out.kind = row.op.kind;
    out.state = row.state;
    out.path = row.op.paths.front();
    out.paths = std::uint32_t(row.op.paths.size());
    out.to = row.op.to;
    out.by = row.op.by;
    out.command = row.op.command;
    out.mine = !account.empty() && row.op.account == account;
    out.code = row.code;
    out.detail = row.detail;
    out.waitsFor = row.waitsFor;
    out.speed = row.speed;
    out.progress = row.progress;

    out.progress.half.clear();
    out.asked = row.op.asked.time_since_epoch().count();
    out.changed = row.changed.time_since_epoch().count();
    return out;
}

// By bytes, where something is carried, else by how many there are.
int Listed::thousandths() const
{
    if (state == FileBook::State::Done)
    {
        return 1000;
    }

    const std::uint64_t all = progress.ofBytes ? progress.ofBytes : progress.ofItems;
    const std::uint64_t done = progress.ofBytes ? progress.bytes : progress.items;

    return !progress.counted || all == 0 ? -1 : int(std::min(done, all) * 1000.0 / double(all));
}

std::int64_t Listed::secondsLeft() const
{
    const bool runs = state == FileBook::State::Running && speed > 0 && progress.counted;

    return runs && progress.ofBytes >= progress.bytes ? std::int64_t((progress.ofBytes - progress.bytes) / speed) : -1;
}

Json Listed::toJson() const
{
    return Json()
        .set("number", std::int64_t(number))
        .set("kind", Operation::name(kind))
        .set("state", FileBook::name(state))
        .set("path", path)
        .set("paths", std::int64_t(paths))
        .set("to", to)
        .set("by", by)
        .set("command", command)
        .set("code", code)
        .set("detail", detail)
        .set("waits_for", std::int64_t(waitsFor))
        .set("speed", std::int64_t(speed))
        .set("counted", progress.counted)
        .set("bytes", std::int64_t(progress.bytes))
        .set("of_bytes", std::int64_t(progress.ofBytes))
        .set("items", std::int64_t(progress.items))
        .set("of_items", std::int64_t(progress.ofItems))
        .set("left", std::int64_t(progress.left))
        .set("now", progress.now)
        .set("asked", asked)
        .set("changed", changed);
}

std::optional<Listed> Listed::read(const Json& json)
{
    const auto kind = Operation::kindOf(json["kind"].asString());
    const auto state = FileBook::stateOf(json["state"].asString());

    const auto count = [&](const char* key)
    {
        return std::uint64_t(std::max<std::int64_t>(0, json[key].asInt()));
    };

    const std::uint64_t paths = count("paths");

    if (!kind || !state || paths == 0 || paths > Operation::kPaths || count("number") == 0)
    {
        return std::nullopt;
    }

    Listed out;
    out.number = count("number");
    out.kind = *kind;
    out.state = *state;
    out.path = json["path"].asString();
    out.paths = std::uint32_t(paths);
    out.to = json["to"].asString();
    out.by = json["by"].asString();
    out.command = json["command"].asString();
    out.code = json["code"].asString();
    out.detail = json["detail"].asString();
    out.waitsFor = count("waits_for");
    out.speed = count("speed");

    out.progress =
    {
        json["counted"].asBool(),
        count("bytes"),
        count("of_bytes"),
        count("items"),
        count("of_items"),
        count("left"),
        json["now"].asString(),
        {}
    };

    out.asked = std::int64_t(count("asked"));
    out.changed = std::int64_t(count("changed"));
    return out;
}

} // namespace updraft::files
