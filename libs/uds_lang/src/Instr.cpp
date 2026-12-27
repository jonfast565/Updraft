#include "updraft/uds/Instr.h"

#include "ProgramJson.h"

namespace updraft::uds
{

using base::Json;

Json Instr::toJson() const
{
    Json o = Json::Object{};
    o.set("op", op);

    if (!args.empty())
    {
        o.set("a", ProgramJson::strArray(args));
    }

    if (!flags.empty())
    {
        Json f = Json::Object{};

        for (const auto& [k, v] : flags)
        {
            f.set(k, ProgramJson::strArray(v));
        }

        o.set("fl", f);
    }

    if (!data.isNull())
    {
        o.set("d", data);
    }

    if (target >= 0)
    {
        o.set("t", target);
    }

    o.set("l", line);

    if (file != 0)
    {
        o.set("f", file);
    }

    if (nofail)
    {
        o.set("nf", true);
    }

    return o;
}

std::optional<Instr> Instr::fromJson(const Json& o, std::string* err)
{
    Instr i;
    i.op = ProgramJson::str(o["op"]);

    if (i.op.empty())
    {
        if (err)
        {
            *err = "instruction without op";
        }

        return std::nullopt;
    }

    i.args = ProgramJson::strs(o["a"]);

    for (const auto& [k, v] : o["fl"].object())
    {
        i.flags[k] = ProgramJson::strs(v);
    }

    i.data = o["d"];
    i.target = o.contains("t") ? ProgramJson::num(o["t"], -1) : -1;
    i.line = ProgramJson::num(o["l"]);
    i.file = ProgramJson::num(o["f"]);
    i.nofail = o["nf"].asBool();
    return i;
}

} // namespace updraft::uds
