#include "updraft/uds/Instr.h"

#include "ProgramJson.h"

namespace updraft::uds
{

using base::Json;

Json Instr::toJson() const
{
    Json json = Json::Object{};

    json.set("op", op);

    if (!args.empty())
    {
        json.set("a", ProgramJson::strArray(args));
    }

    if (!flags.empty())
    {
        Json object = Json::Object{};

        for (const auto& [k, v] : flags)
        {
            object.set(k, ProgramJson::strArray(v));
        }

        json.set("fl", object);
    }

    if (!data.isNull())
    {
        json.set("d", data);
    }

    if (target >= 0)
    {
        json.set("t", target);
    }

    json.set("l", line);

    if (file != 0)
    {
        json.set("f", file);
    }

    if (nofail)
    {
        json.set("nf", true);
    }

    return json;
}

std::optional<Instr> Instr::fromJson(const Json& o, std::string* err)
{
    Instr instr;
    instr.op = ProgramJson::str(o["op"]);

    if (instr.op.empty())
    {
        if (err)
        {
            *err = "instruction without op";
        }

        return std::nullopt;
    }

    instr.args = ProgramJson::strs(o["a"]);

    for (const auto& [k, v] : o["fl"].object())
    {
        instr.flags[k] = ProgramJson::strs(v);
    }

    instr.data = o["d"];
    instr.target = o.contains("t") ? ProgramJson::num(o["t"], -1) : -1;
    instr.line = ProgramJson::num(o["l"]);
    instr.file = ProgramJson::num(o["f"]);
    instr.nofail = o["nf"].asBool();
    return instr;
}

} // namespace updraft::uds
