#include "GitHubSetupCommand.h"

#include "updraft/agent_work/GitHubSetup.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Time.h"
#include "updraft/base/TrustedPath.h"

#include <iostream>

using namespace updraft;
using agent::GitHubSetup;

base::CommandLine GitHubSetupCommand::options()
{
    base::CommandLine line("updraftd github-setup",
                           "Gives this machine the GitHub App its build pools get runners with. Run it as root.");

    line.positionals(0, 0, "");
    line.add({ "organization", "name", "the GitHub organization the App is installed in", "" })
        .add({ "app", "id", "the App's client ID", "" })
        .add({ "key", "file", "the private key GitHub gave you for it (.pem)", "" })
        .add({ "group", "name", "the runner group to look at", "Default" })
        .add({ "config", "file", "the agent's config", "/etc/updraft/agent.json" })
        .add({ "dry-run", "", "only try it with GitHub", "" });
    return line;
}

int GitHubSetupCommand::fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return 1;
}

int GitHubSetupCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();
    std::string why;

    if (!line.parse(args, &why))
    {
        std::cerr << "error: " << why << " (see --help)\n";
        return 3;
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return 0;
    }

    const std::string file = line.value("config");

    if (!base::TrustedPath::isTrusted(file, &why))
    {
        return fail("the agent's config: " + why);
    }

    const auto text = base::Fs::readFile(file, 1 << 20, &why);

    if (!text)
    {
        return fail("cannot read " + file + ": " + why);
    }

    const auto key = base::Fs::readFile(line.value("key"), 1 << 16, &why);

    if (!key)
    {
        return fail("cannot read the key file (--key): " + why);
    }

    const auto log = [](const std::string& l)
    {
        std::cout << l << "\n";
    };

    GitHubSetup setup({ line.value("organization"), line.value("app"), *key, line.value("group") },
                      build_pool::GitHubRunners::overHttps(), &base::Time::now, log);
    const auto made = setup.run(*text, &why);

    if (!made)
    {
        return fail(why);
    }

    if (line.isSet("dry-run"))
    {
        std::cout << "nothing was changed (--dry-run)\n";
        return 0;
    }

    if (!base::Fs::writeFileAtomic(file, *made, base::Fs::Access::Private, &why))
    {
        return fail("cannot write " + file + ": " + why);
    }

    std::cout << "wrote " << file << "\nthe key file is not needed any more: delete it\nnext: restart the agent\n";
    return 0;
}
