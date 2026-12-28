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

bool TokenFile::loadAt(const std::vector<std::string>& args, std::size_t index, std::string* why)
{
    for (const std::string name : { "--token-file", "--fleet-token-file" })
    {
        const bool joined = args[index].starts_with(name + "=");

        if (!joined && (args[index] != name || index + 1 == args.size()))
        {
            continue;
        }

        const std::string path = joined ? args[index].substr(name.size() + 1) : args[index + 1];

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

    return true;
}

bool TokenFile::load(const std::vector<std::string>& args, std::string* why)
{
    for (std::size_t i = 0; i < args.size() && args[i] != "--"; ++i)
    {
        if (!loadAt(args, i, why))
        {
            return false;
        }
    }

    return true;
}
