#include "MacroCommand.h"

#include "fleet/FleetVerb.h"
#include "push/MacroPush.h"

#include <cstdio>
#include <iostream>
#include <string>
#include <vector>

int MacroCommand::run(const std::vector<std::string>& args)
{
    if (args.size() != 2 || args[0] != "check")
    {
        std::cerr << "usage: updraftctl fleet macro check FILE\n";
        return FleetVerb::kUsage;
    }

    updraft::fleet::Macro macro;

    if (!MacroPush::readFile(args[1], &macro))
    {
        return FleetVerb::kFail;
    }

    char seconds[32];

    std::snprintf(seconds, sizeof seconds, "%.1f", double(macro.durationMs()) / 1000);
    std::cout << "\"" << macro.name << "\" OK: " << macro.steps.size() << " step(s), " << seconds << " s"
              << (macro.repeat > 1 ? " in " + std::to_string(macro.repeat) + " passes" : std::string()) << "\n";
    return FleetVerb::kOk;
}
