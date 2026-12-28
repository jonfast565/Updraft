#include "EmbeddedErrand.h"

#include "updraft/agent/OwnFile.h"
#include "updraft/agent/SettingChoices.h"
#include "updraft/base/CommandLine.h"

#include <iostream>
#include <string_view>
#ifdef __APPLE__
#include <dlfcn.h>
#endif

using namespace updraft;

int EmbeddedErrand::run(int argc, char** argv)
{
    if (std::string_view(argv[1]) == "setting-choices")
    {
        std::cout << agent::SettingChoices::here().dump() << std::endl;
        return 0;
    }

    base::CommandLine line("updraft", "Changes the settings of the agent inside the window");

    line.positionals(1, 1, "settings-apply")
        .add({ "config", "file", "The settings file" })
        .add({ "changes", "file", "What to change" })
        .add({ "sha256", "hash", "Of that file" });

    std::string why;
    if (!line.parse(argc, argv, &why))
    {
        std::cerr << "error: " << why << std::endl;
        return 3;
    }

    return agent::OwnFile::run(line.value("config"), line.value("changes"), line.value("sha256"));
}
