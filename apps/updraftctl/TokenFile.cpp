#include "TokenFile.h"

#include "updraft/base/SecretPrompt.h"

std::map<std::string, std::string>& TokenFile::all()
{
    static std::map<std::string, std::string> tokens;
    return tokens;
}

std::string TokenFile::text(const std::string& path)
{
    const auto it = all().find(path);
    return it == all().end() ? std::string() : it->second;
}

bool TokenFile::load(const std::vector<std::string>& args, std::string* why)
{
    for (std::size_t i = 0; i < args.size() && args[i] != "--"; ++i)
    {
        for (const std::string name : { "--token-file", "--fleet-token-file" })
        {
            const bool joined = args[i].starts_with(name + "=");

            if (!joined && (args[i] != name || i + 1 == args.size()))
            {
                continue;
            }

            const std::string path = joined ? args[i].substr(name.size() + 1) : args[i + 1];

            if (all().contains(path))
            {
                continue;
            }

            const auto token = updraft::base::SecretPrompt::fromFile(path, why);

            if (!token)
            {
                *why = name + " " + path + ": " + *why;
                return false;
            }

            all()[path] = *token;
        }
    }

    return true;
}
