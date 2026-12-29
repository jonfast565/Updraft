#include "InstallerCommand.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Packager.h"
#include "updraft/packager/Recognizer.h"

#include <algorithm>
#include <filesystem>
#include <iostream>
#include <map>

using namespace updraft;
using packager::Finding;
using packager::Recipe;
using Way = Recipe::Way;

namespace
{

constexpr int kOk = 0;
constexpr int kFail = 1;
constexpr int kUsage = 2;

}

base::CommandLine InstallerCommand::options()
{
    base::CommandLine line(
        "updraftctl installer",
        "An installer of the system's own kind from a file or a folder, for computers without Updraft");

    line.add({ "output", "file", "Output file; its ending says what is made: .deb or .rpm", "", { "o" } })
        .add({ "make", "kind", "deb or rpm, when the ending doesn't say it", "" })
        .add({ "name", "text", "Name (default: what the file says)", "" })
        .add({ "id", "id", "Product ID; keep it the same for every version (default: from the name)", "" })
        .add({ "version", "version", "Three numbers, like 1.2.0 (default: what the file says)", "" })
        .add({ "publisher", "text", "Who it is from (default: what the file says)", "" })
        .add({ "system", "platform", "The system it is for, like linux-arm64 (default: the likeliest)", "" })
        .add({ "folder", "path", "Folder to install in (default: the usual one)", "" })
        .add({ "opens", "file", "Of a folder: the file people start (default: the likeliest)", "" })
        .add({ "no-menu", "", "Add it neither to the menu nor to the terminal's programs", "" })
        .positionals(0, 1, "FILE|FOLDER");
    return line;
}

int InstallerCommand::usage(const std::string& why)
{
    std::cerr << "error: " << why
              << "\nusage: updraftctl installer FILE|FOLDER -o OUT.deb|OUT.rpm [--name N] [--id ID] "
              << "[--version V] [--publisher P] [--system S] [--folder F] [--opens FILE] [--no-menu]\n";
    return kUsage;
}

int InstallerCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();
    std::string why;

    if (!line.parse(args, &why))
    {
        return usage(why);
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return kOk;
    }

    if (line.positional().size() != 1 || line.value("output").empty())
    {
        return usage("give a file or a folder, and an output file with -o");
    }

    const auto way = wayOf(line);

    if (!way)
    {
        return usage("the output file has to end in .deb or .rpm, or --make has to name one of them");
    }

    const auto found = packager::Recognizer().look(line.positional().front(), &why);

    if (!found)
    {
        std::cerr << "error: " << line.positional().front() << " can't be packaged: " << why << "\n";
        return kFail;
    }

    return make(*found, recipeOf(*found, line, *way), line.value("output"));
}

std::optional<Way> InstallerCommand::wayOf(const base::CommandLine& line)
{
    std::string kind = line.value("make");

    if (kind.empty())
    {
        const std::string ending = base::Fs::utf8(base::Fs::path(line.value("output")).extension());

        kind = ending.empty() ? "" : base::Text::lower(ending.substr(1));
    }

    for (const Way way : { Way::Deb, Way::Rpm })
    {
        if (Recipe::wayId(way) == kind)
        {
            return way;
        }
    }

    return std::nullopt;
}

std::string InstallerCommand::systemFor(const Finding& found, Way way, const std::string& named)
{
    if (!named.empty())
    {
        return named;
    }

    const auto takesIt = [&](const std::string& platform)
    {
        return std::ranges::count(Recipe::ways(found, platform), way) > 0;
    };

    const auto at = std::ranges::find_if(found.platforms, takesIt);

    return at == found.platforms.end() ? std::string() : *at;
}

Recipe InstallerCommand::recipeOf(const Finding& found, const base::CommandLine& line, Way way)
{
    Recipe recipe = Recipe::suggest(found);
    recipe.way = way;
    recipe.platform = systemFor(found, way, line.value("system"));

    recipe.start.clear(); // nothing is run where it is installed
    recipe.arguments.clear();

    const auto take = [&line](const char* option, std::string* field)
    {
        if (line.isSet(option))
        {
            *field = line.value(option);
        }
    };

    if (line.isSet("name"))
    {
        recipe.name = line.value("name");
        recipe.product = packager::FileName::productId(recipe.name);
    }

    take("id", &recipe.product);
    take("version", &recipe.version);
    take("publisher", &recipe.publisher);
    take("folder", &recipe.folder);
    take("opens", &recipe.opens);

    if (line.isSet("no-menu"))
    {
        recipe.offer = false;
        recipe.opens.clear();
    }

    return recipe;
}

std::string InstallerCommand::optionOf(Recipe::Field field)
{
    using Field = Recipe::Field;

    static const std::map<Field, std::string> options
    {
        {
            Field::Product,
            "--id"
        },
        {
            Field::Name,
            "--name"
        },
        {
            Field::Version,
            "--version"
        },
        {
            Field::Platform,
            "--system"
        },
        {
            Field::Folder,
            "--folder"
        },
        {
            Field::Publisher,
            "--publisher"
        },
    };

    const auto it = options.find(field);

    return it == options.end() ? "the file" : it->second;
}

int InstallerCommand::make(const Finding& found, const Recipe& recipe, const std::string& output)
{
    if (recipe.platform.empty())
    {
        std::cerr << "error: no " << Recipe::wayId(recipe.way) << " can be made from this: it is for another system\n";
        return kFail;
    }

    if (const auto problems = recipe.problems(found); !problems.empty())
    {
        for (const auto& problem : problems)
        {
            std::cerr << "error: " << optionOf(problem.field) << ": " << problem.text << "\n";
        }

        return kUsage;
    }

    std::error_code ec;
    const std::string file = base::Fs::utf8(std::filesystem::absolute(base::Fs::path(output), ec).lexically_normal());

    const auto made = packager::Packager().save(found, recipe, file);
    if (!made.ok())
    {
        std::cerr << "error: " << made.error << "\n";
        return kFail;
    }

    std::cout << "wrote " << file << " (" << recipe.name << " " << recipe.version << ", " << recipe.platform << ")\n";
    return kOk;
}
