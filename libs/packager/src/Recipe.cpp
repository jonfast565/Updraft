#include "updraft/packager/Recipe.h"

#include "LayoutMaker.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/installers/MsiWriter.h"
#include "updraft/installers/SetupWriter.h"
#include "updraft/mac_apps/SigningIdentity.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/Platforms.h"
#include "updraft/stuffit/StuffItWriter.h"

#include <algorithm>

namespace updraft::packager
{

using base::Text;
using Kind = Finding::Kind;
using Way = Recipe::Way;
using Type = InstallerSpec::Type;

namespace
{

constexpr int kRestartNeeded = 3010; // Windows Installer's own number for it

}

bool Recipe::hasControl(const std::string& s)
{
    const auto matches = [](char c)
    {
        return static_cast<unsigned char>(c) < 0x20 || c == 0x7f;
    };

    return std::ranges::any_of(s, matches);
}

// An absolute path on the machine it is for, which need not be a path here.
bool Recipe::isFolderOn(const std::string& os, const std::string& path)
{
    const std::string replaced = Text::replaceAll(path, "\\", "/");

    const auto parts = Text::split(replaced, '/');
    if (hasControl(replaced) || Text::contains(replaced, "\"") || std::ranges::find(parts, "..") != parts.end())
    {
        return false;
    }

    const bool drive = replaced.size() > 3 && Text::lower(replaced.substr(0, 1)) >= "a" &&
                       Text::lower(replaced.substr(0, 1)) <= "z" && replaced.substr(1, 2) == ":/";

    return os.starts_with("windows") ? drive : replaced.size() > 1 && replaced.front() == '/' && replaced[1] != '/';
}

std::vector<Way> Recipe::ways(const Finding& found, const std::string& platform)
{
    const bool old = Platforms::old(platform);
    switch (found.kind)
    {
    case Kind::Installer:
        if (old || found.type != Type::Custom)
        {
            return { Way::Installer };
        }

        return { Way::Installer, Way::Package };
    case Kind::DiskImage:
    case Kind::OldArchive:
        return { Way::Installer };
    case Kind::MacApp:
        return old ? std::vector<Way>{ Way::Image } : std::vector<Way>{ Way::Image, Way::MacPackage };
    case Kind::UpdraftPackage:
        return { Way::AsIs };
    case Kind::Program:
        if (old)
        {
            return forOldWindows(platform) ? std::vector<Way>{ Way::Installer, Way::Setup }
                                           : std::vector<Way>{ Way::Installer };
        }

        return Platforms::os(platform) == "windows"
                   ? std::vector<Way>{ Way::Package, Way::Installer, Way::Setup, Way::Msi }
                   : bareWays(found, platform);
    case Kind::Script:
        return { old ? Way::Installer : Way::Package };
    case Kind::LinuxPackage:
        return { Way::Package };
    case Kind::Folder:
    case Kind::File:
        return bareWays(found, platform);
    }

    return { Way::Package };
}

bool Recipe::forOldWindows(const std::string& platform)
{
    return platform == "windows9x-x86" || platform == "windowsnt-x86";
}

std::vector<Way> Recipe::bareWays(const Finding&, const std::string& platform)
{
    if (Platforms::os(platform) == "linux")
    {
        return { Way::Package, Way::Deb, Way::Rpm };
    }

    if (Platforms::os(platform) == "macos")
    {
        return { Way::Package, Way::MacPackage, Way::FilesImage };
    }

    if (Platforms::os(platform) == "macos9")
    {
        return { Way::StuffIt };
    }

    if (Platforms::os(platform) == "windows")
    {
        return { Way::Package, Way::Setup, Way::Msi };
    }

    if (forOldWindows(platform))
    {
        return { Way::Setup };
    }

    return { Way::Package };
}

bool Recipe::bare(Way way)
{
    return way == Way::Deb || way == Way::Rpm || way == Way::MacPackage || way == Way::FilesImage ||
           way == Way::StuffIt || way == Way::Msi || way == Way::Setup;
}

bool Recipe::hasFolder(const Finding& found) const
{
    // An application goes where applications are
    return way == Way::Package || (hasPlace() && !found.in(Kind::MacApp));
}

bool Recipe::hasPlace() const
{
    return bare() && way != Way::FilesImage && way != Way::StuffIt;
}

std::string Recipe::unavailable(Way way)
{
    if (way == Way::Msi)
    {
        return installers::MsiWriter::missing();
    }

    if (way == Way::Setup)
    {
        return installers::SetupWriter::missing();
    }

#ifdef __APPLE__
    return {};
#else
    return way == Way::MacPackage || way == Way::FilesImage ? "Only a Mac can make it" : "";
#endif
}

std::string Recipe::wayId(Way way)
{
    switch (way)
    {
    case Way::Installer:
        return "vendor";
    case Way::Image:
        return "dmg";
    case Way::Package:
        return "upkg";
    case Way::AsIs:
        return "finished";
    case Way::Deb:
        return "deb";
    case Way::Rpm:
        return "rpm";
    case Way::MacPackage:
        return "pkg";
    case Way::FilesImage:
        return "dmg";
    case Way::StuffIt:
        return "sit";
    case Way::Msi:
        return "msi";
    case Way::Setup:
        return "exe";
    }

    return {};
}

std::string Recipe::ending() const
{
    switch (way)
    {
    case Way::Image:
    case Way::FilesImage:
        return ".dmg";
    case Way::MacPackage:
        return ".pkg";
    case Way::StuffIt:
        return ".sit";
    case Way::Msi:
        return ".msi";
    case Way::Setup:
        return ".exe";
    case Way::Deb:
        return ".deb";
    case Way::Rpm:
        return ".rpm";
    case Way::Package:
    case Way::AsIs:
        return ".upkg";
    case Way::Installer:
        break;
    }

    return {};
}

std::string Recipe::agentProblem() const
{
    if (way == Way::Deb || way == Way::Rpm)
    {
        return "Agents take no " + ending() + " by itself: make an Updraft package for a release";
    }

    if (way == Way::FilesImage)
    {
        return "Agents take a .dmg only with an application on it: make an Updraft package for a release";
    }

    return {};
}

Recipe Recipe::suggest(const Finding& found)
{
    Recipe recipe;
    recipe.platform = found.platforms.empty() ? std::string() : found.platforms.front();
    recipe.way = ways(found, recipe.platform).front();
    recipe.name = found.name;
    recipe.product = found.in(Kind::UpdraftPackage) ? found.name : FileName::productId(found.name);
    recipe.version = found.version;
    recipe.publisher = found.company;

    // A setup program nobody knows the silent switch of would wait for a click that never comes.
    recipe.attended = found.in(Kind::Installer) && found.type == Type::Custom && found.quiet.empty();
    recipe.arguments = found.quiet;

    if (found.in(Kind::Script) || found.in(Kind::LinuxPackage))
    {
        recipe.start = FileName::plain(base::Fs::utf8(base::Fs::path(found.path).filename()));
    }

    if (found.in(Kind::Folder) && !found.starters.empty())
    {
        recipe.opens = found.starters.front();

        const std::string lower = Text::lower(found.starters.front());
        if (Text::contains(lower, "setup") || Text::contains(lower, "install"))
        {
            recipe.start = found.starters.front();
        }
    }

    return recipe;
}

std::optional<Recipe::Problem> Recipe::problem(const Finding& found) const
{
    const auto all = problems(found);

    return all.empty() ? std::nullopt : std::optional(all.front());
}

std::vector<Recipe::Problem> Recipe::problems(const Finding& found) const
{
    const auto known = [&](Way w)
    {
        const auto all = ways(found, platform);

        return std::ranges::find(all, w) != all.end();
    };

    if (std::ranges::find(found.platforms, platform) == found.platforms.end() || !known(way))
    {
        return { { Field::Platform, "Choose a system it can run on" } };
    }

    std::vector<Problem> out;

    const auto add = [&out](Field f, std::string text)
    {
        if (!text.empty())
        {
            out.push_back({ f, std::move(text) });
        }
    };

    if (way != Way::AsIs)
    {
        add(Field::Name, name.empty()                    ? "Give it a name"
                         : FileName::plain(name) != name ? "The name can't hold symbols like \" $ / :"
                         : way == Way::StuffIt && Text::utf16Length(name) > legacy::StuffItWriter::kLongestName
                             ? "An old Mac takes up to 31 characters"
                             : "");
    }

    if (way != Way::AsIs)
    {
        add(Field::Product, FileName::isProductId(product) ? "" : "Use letters, numbers and dashes");
    }

    add(Field::Version, version.empty()                  ? "Give it a version"
                        : !base::Version::parse(version) ? "Use three numbers, like 1.2.0"
                        : way == Way::Msi                ? installers::MsiWriter::versionProblem(version)
                                                         : "");
    add(Field::Arguments, argumentsProblem(found));

    add(Field::Make, unavailable(way));

    if (showsPublisher())
    {
        add(Field::Publisher, Text::trimmed(publisher).empty() ? "Say who it is from"
                              : hasControl(publisher)          ? "It holds characters that can't be shown"
                                                               : "");
    }

    if (!hasFolder(found))
    {
        return out;
    }

    if (!folder.empty() && !isFolderOn(Platforms::os(platform), folder))
    {
        add(Field::Folder, "Give a whole path, like " + usualFolder(found));
    }

    if (!start.empty() && FileName::plain(start) != start)
    {
        add(Field::Start, "Its name holds symbols a command can't");
    }

    return out;
}

std::string Recipe::argumentsProblem(const Finding& found) const
{
    if (arguments.size() > InstallerSpec::kMaxArgs)
    {
        return "Too many arguments";
    }

    for (const std::string& a : arguments)
    {
        if (a.empty() || a.size() > InstallerSpec::kMaxArgLength || hasControl(a) || Text::contains(a, "\""))
        {
            return "Leave out quotation marks inside an argument";
        }
    }

    std::string why;

    if (way == Way::AsIs || (!asVendor() && (way == Way::Package || bare())) ||
        InstallerSpec::fromJson(installer(found).toJson(), &why))
    {
        return {};
    }

    return why;
}

std::optional<std::vector<std::string>> Recipe::readArguments(const std::string& typed)
{
    auto words = base::Process::splitCommand(typed + " x"); // an open quotation mark would swallow the x

    if (words.empty() || words.back() != "x")
    {
        return std::nullopt;
    }

    words.pop_back();
    return words;
}

std::string Recipe::usualFolder(const Finding& found) const
{
    const std::string os = Platforms::os(platform);
    const bool leftBehind =
        found.in(Kind::Script) || found.in(Kind::LinuxPackage); // run once; it is not something people open

    if (os.starts_with("windows"))
    {
        return (leftBehind ? "C:\\ProgramData\\" : "C:\\Program Files\\") + name;
    }

    if (os == "macos" || os == "macosx")
    {
        return (leftBehind ? "/Library/Application Support/" : "/Applications/") + name;
    }

    // A folder's path begins with its disc there; this is the one of the Raspberry Pi's card.
    if (os == "riscos")
    {
        return (leftBehind ? "/SDFS::RISCOSpi.$/Public/" : "/SDFS::RISCOSpi.$/Apps/") + name;
    }

    return (leftBehind ? "/var/lib/" : "/opt/") + name;
}

InstallerSpec Recipe::installer(const Finding& found) const
{
    InstallerSpec spec;
    const bool old = Platforms::old(platform);
    const bool image = way == Way::Image || found.in(Kind::DiskImage);

    if (way == Way::Setup)
    {
        spec.type = Type::Custom;
        spec.args = { "/S" };
        spec.rebootCodes = { kRestartNeeded };

        spec.uninstall = InstallerSpec::Uninstall
        {
            LayoutMaker::folderOf(found, *this) + "\\" + std::string(plain_setup::SetupList::kRemover),
            { "/S" }
        };

        return spec;
    }

    if (way == Way::Msi)
    {
        spec.type = Type::Msi;
        spec.rebootCodes = { kRestartNeeded };
        return spec;
    }

    if (way == Way::MacPackage) // made here, so nothing of a vendor's counts
    {
        spec.type = Type::Pkg;

        if (const std::string team = mac_apps::SigningIdentity::teamOf(signWith); !team.empty())
        {
            spec.signer = InstallerSpec::Signer
            {
                {},
                team
            };
        }

        return spec;
    }

    spec.type = image ? (old ? Type::Custom : Type::Dmg) : found.type.value_or(Type::Custom);

    if (!image)
    {
        spec.args = arguments;
        spec.attended = attended;
    }

    // MSI's own way to say that Windows has to restart; the setup programs made around one pass it on.
    if (Platforms::os(platform) == "windows" && spec.type != Type::Dmg)
    {
        spec.rebootCodes = { kRestartNeeded };
    }

    if (!found.remover.empty())
    {
        spec.uninstall = InstallerSpec::Uninstall
        {
            found.remover,
            { "/S" }
        };
    }

    if (found.signer && !old)
    {
        spec.signer = InstallerSpec::Signer
        {
            {},
            found.signer->team
        };
    }

    return spec;
}

std::string Recipe::offeredIn(const Finding& found, const std::string& platform)
{
    if (!found.in(Kind::Program) && !found.in(Kind::Installer))
    {
        return {};
    }

    if (Platforms::old(platform))
    {
        return {};
    }

    return offeredIn(found.program.value_or(Program()), platform);
}

std::string Recipe::offeredIn(const Program& program, const std::string& platform)
{
    if (!program.windowed || Platforms::os(platform) == "macos")
    {
        return "PATH";
    }

    return Platforms::os(platform) == "windows" ? "Start menu" : "Applications menu";
}

std::string Recipe::offered(const Finding& found) const
{
    if (bare() && !hasPlace())
    {
        return {};
    }

    if (!found.in(Kind::Folder))
    {
        return offer ? offeredIn(found, platform) : std::string();
    }

    return opens.empty() ? std::string()
                         : offeredIn(Program::read(found.path + "/" + opens).value_or(Program()), platform);
}

} // namespace updraft::packager
