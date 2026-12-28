#include "TraceHost.h"

#include "updraft/base/Json.h"
#include "updraft/base/Text.h"
#include "updraft/uds/TraceEvent.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace updraft;

void TraceHost::trace(const uds::TraceEvent& e)
{
    for (const auto& [k, v] : e.changed)
    {
        learn(k, v);
    }

    for (const auto& [k, v] : e.vars)
    {
        learn(k, v);
    }

    if (json)
    {
        writeJson(e);
    }

    if (lines)
    {
        printLine(e);
    }

    if (breakOnFail && !e.vars.empty())
    {
        printStop(e);
    }

    std::cout.flush();
}

void TraceHost::writeJson(const uds::TraceEvent& e)
{
    base::Json changed = base::Json::Array{};
    base::Json args = base::Json::Array{};

    for (const auto& [k, v] : e.changed)
    {
        changed.push(base::Json().set("var", k).set("value", mask(v)));
    }

    for (const std::string& a : e.args)
    {
        args.push(mask(a));
    }

    base::Json otherJson;

    otherJson.set("file", e.file)
        .set("line", e.line)
        .set("kind", e.kind)
        .set("op", e.op)
        .set("args", args)
        .set("ok", e.ok)
        .set("journal_rows", e.journalRowsAfter - e.journalRowsBefore)
        .set("changed", changed);

    if (!e.error.empty())
    {
        otherJson.set("error", mask(e.error));
    }

    if (e.dryRun)
    {
        otherJson.set("dry_run", true);
    }

    *json << otherJson.dump() << '\n';
}

void TraceHost::printLine(const uds::TraceEvent& e)
{
    std::string text = e.file + ":" + std::to_string(e.line) + "  ";

    if (e.kind == "if")
    {
        text += std::string("If → ") + (e.ok ? "true" : "false");
    }
    else
    {
        std::vector<std::string> list;

        for (const std::string& x : e.args)
        {
            list.push_back(quoted(x));
        }

        text += e.op + (list.empty() ? std::string() : ' ' + base::Text::join(list, " "));
        text += e.dryRun ? std::string(" → dry run") : e.ok ? std::string(" → ok") : " → FAILED: " + e.error;

        const int rows = e.journalRowsAfter - e.journalRowsBefore;
        if (rows > 0)
        {
            text += " (journal +" + std::to_string(rows) + ")";
        }
    }

    std::cout << mask(text) << "\n";

    for (const auto& [k, v] : e.changed)
    {
        std::cout << mask("    $" + k + " = " + quoted(v)) << "\n";
    }
}

void TraceHost::printStop(const uds::TraceEvent& e)
{
    std::cout << "--- stopped at " << e.file << ":" << e.line << " (" << e.op << " failed). Variables:\n";

    for (const auto& [k, v] : e.vars)
    {
        if (!v.empty() || !scratchVar(k))
        {
            std::cout << mask("    $" + k + " = " + quoted(v)) << "\n";
        }
    }

    std::cout << "--- " << e.journalRowsAfter << " journal row(s) written; they are rolled back now.\n";
}
