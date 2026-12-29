#include "updraft/packager/Recognizer.h"

#include "Archive.h"
#include "SetupMaker.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/base/Version.h"
#include "updraft/installers/OwnSetup.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/mac_apps/Tool.h"
#include "updraft/package/Package.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/InstallerSniffer.h"
#include "updraft/packager/PackageFacts.h"
#include "updraft/packager/Platforms.h"

#include <algorithm>
#include <filesystem>
#include <map>

namespace updraft::packager
{

using base::Fs;
using base::Text;
using mac_apps::AppBundle;
using mac_apps::CodeSign;
using mac_apps::DiskImage;
using Kind = Finding::Kind;
using Type = InstallerSpec::Type;
namespace fs = std::filesystem;

namespace
{

constexpr int kDeepest = 3; // an archive in a disk image in an archive
constexpr int kMostFiles = 100000;
constexpr std::int64_t kLargest = std::int64_t(8) << 30; // what a package may hold

}

std::string Recognizer::endingOf(const std::string& path)
{
    return Text::lower(Fs::utf8(Fs::path(path).extension()));
}

std::string Recognizer::tooMuch(const std::string& folder)
{
    int files = 0;
    std::int64_t size = 0;
    std::error_code ec;

    for (fs::recursive_directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        if (it->is_symlink(ec))
        {
            continue;
        }

        if (it->is_regular_file(ec))
        {
            size += std::int64_t(it->file_size(ec));
        }

        if (++files > kMostFiles)
        {
            return "it holds more than 100,000 files";
        }

        if (size > kLargest)
        {
            return "it is larger than 8 GB";
        }
    }

    if (ec)
    {
        return "it cannot be read: " + ec.message();
    }

    return files == 0 ? "it is empty" : "";
}

Finding Recognizer::named(Kind kind, const std::string& what, const std::string& path)
{
    Finding finding;
    finding.kind = kind;
    finding.what = what;
    finding.path = path;

    return finding;
}

std::optional<Finding> Recognizer::look(const std::string& path, std::string* why) const
{
    const std::string whole = Fs::absolutePath(path);

    std::error_code ec;
    if (!fs::exists(Fs::path(whole), ec))
    {
        *why = "there is nothing at " + whole;

        return std::nullopt;
    }

    auto f = lookAt(whole, 0, why);

    if (!f)
    {
        return f;
    }

    if (f->name.empty())
    {
        f->name = Fs::utf8(Fs::path(whole).stem());
    }

    f->name = FileName::plain(f->name);

    if (f->version.empty())
    {
        return f;
    }

    const FileName::Version version = FileName::version(f->version);

    if (version.cut)
    {
        f->notes.push_back("Its version is " + f->version + ". Releases have three numbers, so the rest is left out.");
    }

    f->version = version.text;
    return f;
}

std::optional<Finding> Recognizer::lookAt(const std::string& path, int depth, std::string* why) const
{
    if (depth > kDeepest)
    {
        *why = "it is packed too many times over";

        return std::nullopt;
    }

    std::error_code ec;
    auto currentFolder = fs::is_directory(Fs::path(path), ec) ? folder(path, why) : file(path, depth, why);

    if (!currentFolder)
    {
        return currentFolder;
    }

    // What it does not say itself, the name may: first that of what was found, then those of what it was found in.
    const FileName::Parts said = FileName::split(SetupMaker::nameOf(path));

    if (currentFolder->name.empty())
    {
        currentFolder->name = said.name;
    }

    if (currentFolder->version.empty() && !FileName::version(said.version).text.empty())
    {
        currentFolder->version = said.version;
        currentFolder->guessed = true;
    }

    return currentFolder;
}

std::optional<Finding> Recognizer::file(const std::string& path, int depth, std::string* why) const
{
    std::error_code ec;

    if (!fs::is_regular_file(Fs::path(path), ec))
    {
        *why = "it is neither a file nor a folder";

        return std::nullopt;
    }

    if (fs::file_size(Fs::path(path), ec) == 0 || ec)
    {
        *why = ec ? "it cannot be read" : "it is empty";

        return std::nullopt;
    }

    const std::string ending = endingOf(path);

    if (ending == ".upkg")
    {
        return updraftPackage(path, why);
    }

    if (ending == ".dmg")
    {
        return diskImage(path, depth, why);
    }

    if (Archive::isOne(path))
    {
        return archive(path, depth, why);
    }

    if (ending == ".sit")
    {
        Finding finding = named(Kind::OldArchive, "StuffIt archive", path);
        finding.type = Type::Custom;
        finding.platforms = { "macos9-ppc", "macos9-m68k", "macosx-ppc", "macosx-x86" };

        return finding;
    }

    if (auto found = byEnding(path, ending))
    {
        return found;
    }

    if (const auto list = ending == ".exe" ? installers::OwnSetup::read(path) : std::nullopt)
    {
        return ownSetup(path, *list);
    }

    std::string unknown;
    if (const auto type = InstallerSniffer::typeOf(path, {}, &unknown))
    {
        return installer(path, *type);
    }

    if (auto currentProgram = program(path))
    {
        return currentProgram;
    }

    Finding finding = named(Kind::File, "File", path);
    finding.platforms = Platforms::of({ "macos", "windows", "linux" });

    finding.platforms.insert(finding.platforms.end(),
                             { "macos9-ppc", "macos9-m68k", "windows9x-x86", "windowsnt-x86" }); // as a .sit or an .exe

    return finding;
}

std::optional<Finding> Recognizer::byEnding(const std::string& path, const std::string& ending)
{
    const auto it = knownEndings().find(ending);

    if (it == knownEndings().end())
    {
        return std::nullopt;
    }

    const Known& known = it->second;

    if (known.kind == Kind::Script && Fs::readPrefix(path, 1 << 20).value_or("").find('\0') != std::string::npos)
    {
        return std::nullopt; // only called one
    }

    Finding finding = named(known.kind, known.what, path);
    finding.platforms = Platforms::of(known.systems);

    finding.platforms.insert(finding.platforms.end(), known.old.begin(), known.old.end());

    if (known.kind == Kind::Script)
    {
        finding.type = Type::Custom;
    }

    const std::string arch = FileName::split(SetupMaker::nameOf(path)).arch;
    if (known.kind == Kind::LinuxPackage && !arch.empty())
    {
        finding.platforms = { "linux-" + arch };
    }

    return finding;
}

const std::map<std::string, Recognizer::Known>& Recognizer::knownEndings()
{
    static const std::map<std::string, Known> table =
    {
        {
            ".sh",
            { Kind::Script, "Shell script", { "macos", "linux" }, { "macosx-x86", "macosx-ppc" } }
        },
        {
            ".command",
            { Kind::Script, "Shell script", { "macos" }, {} }
        },
        {
            ".applescript",
            { Kind::Script, "AppleScript", { "macos" }, { "macosx-x86", "macosx-ppc", "macos9-ppc", "macos9-m68k" } }
        },
        {
            ".bat",
            { Kind::Script, "Batch file", { "windows" }, { "windows9x-x86" } }
        },
        {
            ".cmd",
            { Kind::Script, "Batch file", { "windows" }, {} }
        },
        {
            ".ps1",
            { Kind::Script, "PowerShell script", { "windows" }, {} }
        },
        {
            ".deb",
            { Kind::LinuxPackage, "Debian package", { "linux" }, {} }
        },
        {
            ".rpm",
            { Kind::LinuxPackage, "RPM package", { "linux" }, {} }
        },
    };

    return table;
}

Finding Recognizer::installer(const std::string& path, Type type)
{
    static const std::map<Type, const char*> what =
    {
        {
            Type::Msi,
            "MSI installer"
        },
        {
            Type::Nsis,
            "NSIS installer"
        },
        {
            Type::Inno,
            "Inno Setup installer"
        },
        {
            Type::Pkg,
            "macOS package"
        },
        {
            Type::Custom,
            "Setup program"
        }
    };

    Finding finding = named(Kind::Installer, what.at(type), path);
    finding.type = type;

    if (type == Type::Pkg)
    {
        const PackageFacts facts = PackageFacts::read(path);

        finding.name = facts.name;
        finding.version = facts.version;
        finding.signer = CodeSign::signer(path);
        finding.platforms = { "macos-arm64", "macos-x64" };
        return finding;
    }

    finding.program = Program::read(path);
    finding.picture = AppPicture::of(path);

    if (finding.program)
    {
        finding.name = finding.program->name;
        finding.version = finding.program->version;
        finding.company = finding.program->company;
    }

    const bool arm = finding.program && finding.program->runsOn("arm64");

    finding.platforms =
        arm ? std::vector<std::string>{ "windows-arm64" } : std::vector<std::string>{ "windows-x64", "windows-arm64" };

    if (type != Type::Msi && finding.program && finding.program->runsOn("x86"))
    {
        finding.platforms.push_back("windows9x-x86");
    }

    return finding;
}

// A setup program of the packager itself. The program in it is for every Windows; what it carries need not be.
Finding Recognizer::ownSetup(const std::string& path, const plain_setup::SetupList& list)
{
    Finding finding = installer(path, Type::Custom);
    finding.name = list.name;
    finding.version = list.version;
    finding.company = list.publisher;
    finding.quiet = { "/S" };
    finding.remover = installers::OwnSetup::remover(list);
    finding.platforms = { list.system };

    return finding;
}

Finding Recognizer::wrapped(const std::string& path, const SetupMaker& maker)
{
    Finding finding = installer(path, Type::Custom);
    finding.what = maker.what;
    finding.quiet = maker.quiet;

    if (maker.namesItself)
    {
        finding.name.clear();
        finding.version.clear();
        finding.company.clear();
    }

    return finding;
}

std::vector<std::string> Recognizer::platformsOf(const Program& program)
{
    if (program.os == "windows" && program.runsOn("x86"))
    {
        return { "windows-x64", "windows-arm64", "windows9x-x86" };
    }

    std::vector<std::string> platforms;

    for (const char* arch : { "arm64", "x64" })
    {
        if (program.runsOn(arch))
        {
            platforms.push_back(program.os + "-" + arch);
        }
    }

    if (program.os == "macos" && program.runsOn("x86"))
    {
        platforms.push_back("macosx-x86");
    }

    if (program.os == "macos" && program.runsOn("ppc"))
    {
        platforms.push_back("macosx-ppc");
    }

    return platforms;
}

std::optional<Finding> Recognizer::program(const std::string& path)
{
    auto program = Program::read(path);

    if (!program)
    {
        return std::nullopt;
    }

    if (const auto maker = program->os == "windows" ? SetupMaker::of(path, *program) : std::nullopt)
    {
        return wrapped(path, *maker);
    }

    static const std::map<std::string, const char*> what =
    {
        {
            "windows",
            "Windows program"
        },
        {
            "macos",
            "Mac program"
        },
        {
            "linux",
            "Linux program"
        }
    };

    Finding finding =
        named(Kind::Program, program->os == "linux" && program->windowed ? "AppImage" : what.at(program->os), path);
    finding.type = Type::Custom;
    finding.name = program->name;
    finding.version = program->version;
    finding.company = program->company;

    finding.platforms = platformsOf(*program);

    if (finding.platforms.empty())
    {
        return std::nullopt;
    }

    if (program->os == "macos")
    {
        finding.signer = CodeSign::signer(path);
    }

    finding.picture = AppPicture::of(path);
    finding.program = std::move(program);
    return finding;
}

std::optional<Finding> Recognizer::updraftPackage(const std::string& path, std::string* why) const
{
    const auto inspected = pkg::Package::inspect(path);

    if (!inspected)
    {
        *why = "it is not an Updraft package that can be read: " + inspected.error().message;

        return std::nullopt;
    }

    Finding finding = named(Kind::UpdraftPackage, "Updraft package", path);
    finding.name = inspected->info.product;
    finding.version = inspected->info.version;
    finding.platforms = { inspected->info.platform };

    return finding;
}

std::optional<Finding> Recognizer::folder(const std::string& path, std::string* why) const
{
    if (endingOf(path) == ".app")
    {
        return application(path, why);
    }

    if (*why = tooMuch(path); !why->empty())
    {
        return std::nullopt;
    }

    Finding finding = named(Kind::Folder, "Folder", path);
    finding.starters = startersIn(path);
    finding.platforms = Platforms::of({ "macos", "windows", "linux" });

    finding.platforms.insert(finding.platforms.end(),
                             { "macos9-ppc", "macos9-m68k", "windows9x-x86", "windowsnt-x86" }); // as a .sit or an .exe

    return finding;
}

// What sounds like a setup first; the rest by name.
std::vector<std::string> Recognizer::startersIn(const std::string& folder)
{
    static const std::vector<std::string> known =
    {
        ".sh", ".command", ".applescript", ".bat", ".cmd", ".ps1", ".msi", ".pkg", ".deb", ".rpm"
    };

    std::vector<std::string> found;

    std::error_code ec;
    for (fs::directory_iterator it(Fs::path(folder), ec), end; !ec && it != end; it.increment(ec))
    {
        const std::string name = Fs::utf8(it->path().filename());

        if (!it->is_regular_file(ec) || FileName::plain(name) != name)
        {
            continue; // a name that needs quoting is not started
        }

        if (std::ranges::find(known, endingOf(name)) != known.end() || Program::read(folder + "/" + name))
        {
            found.push_back(name);
        }
    }

    std::ranges::sort(found);
    std::ranges::stable_partition(found, SetupMaker::soundsLikeSetup);
    return found;
}

std::optional<Finding> Recognizer::archive(const std::string& path, int depth, std::string* why) const
{
    const auto into = std::make_shared<base::ScratchDir>();

    if (!into->isValid())
    {
        *why = "there is no room to unpack it";

        return std::nullopt;
    }

    if (*why = Archive::unpack(path, into->path(), m_cancelled); !why->empty())
    {
        return std::nullopt;
    }

    const std::string inside = Archive::contents(into->path());
    std::vector<std::string> only;
    std::error_code ec;

    for (fs::directory_iterator it(Fs::path(inside), ec), end; !ec && it != end; it.increment(ec))
    {
        if (!Archive::isLitter(Fs::utf8(it->path().filename())))
        {
            only.push_back(Fs::utf8(it->path()));
        }
    }

    if (only.size() == 1 && fs::is_symlink(Fs::path(only.front()), ec))
    {
        *why = "it holds nothing but a link";

        return std::nullopt;
    } // to itself, for one

    auto f = lookAt(only.size() == 1 ? only.front() : inside, depth + 1, why);

    if (!f)
    {
        return f;
    }

    if (f->in(Kind::Folder))
    {
        f->what = "Archive";

        if (inside == into->path())
        {
            f->name.clear(); // a name made up for unpacking
        }
    }
    else
    {
        f->what += ", from an archive";
    }

    f->unpacked.push_back(into);
    return f;
}

void Recognizer::describeApplication(Finding* f, const std::string& app)
{
    const auto about = AppBundle::read(app);

    if (!about)
    {
        return;
    }

    f->name = about->name.empty() ? Fs::utf8(Fs::path(app).stem()) : about->name;
    f->version = about->version;
    f->program = about->program.empty() ? std::nullopt : Program::read(about->program);
    f->picture = AppPicture::of(app);

    const auto runsOn = [f](const char* arch)
    {
        return f->program && f->program->runsOn(arch);
    };

    if (!f->program || runsOn("arm64") || runsOn("x64"))
    {
        f->platforms.push_back("macos-arm64");
    }

    if (runsOn("x64"))
    {
        f->platforms.push_back("macos-x64");
    }

    if (runsOn("x86"))
    {
        f->platforms.push_back("macosx-x86");
    }

    if (runsOn("ppc"))
    {
        f->platforms.push_back("macosx-ppc");
    }

    if (runsOn("x64") && !runsOn("arm64"))
    {
        f->notes.push_back("It is made for Intel Macs. A Mac with Apple silicon needs Rosetta to open it.");
    }

    f->signer = CodeSign::signer(app);

    if (!f->signer || CodeSign::notarized(app).empty())
    {
        return;
    }

    f->signer.reset();
    f->notes.push_back("Apple has not notarized it, so agents cannot be told to insist on its signer.");
}

// `path` is packaged from a copy: checking it must not change the original, and it may be on a disk image.
std::optional<Finding> Recognizer::application(const std::string& path, std::string* why) const
{
#ifndef __APPLE__
    (void)path;

    *why = "a Mac application can only be packaged on a Mac";

    return std::nullopt;
#else
    const auto into = std::make_shared<base::ScratchDir>();
    const std::string copy = into->path() + "/" + SetupMaker::nameOf(path);
    base::Process::Options options;
    options.timeoutMs = 30 * 60 * 1000;
    options.cancelled = m_cancelled;
    *why = mac_apps::Tool::run("/usr/bin/ditto", { "--noqtn", "--noacl", path, copy }, "it cannot be copied", options);

    if (!why->empty())
    {
        return std::nullopt;
    }

    if (!AppBundle::read(copy) || !AppBundle::dropFinderNotes(copy))
    {
        *why = "it is not a complete application";

        return std::nullopt;
    }

    Finding finding = named(Kind::MacApp, "Mac application", copy);

    finding.unpacked.push_back(into);
    describeApplication(&finding, copy);

    if (finding.platforms.empty())
    {
        *why = "it is not made for a Mac this knows";

        return std::nullopt;
    }

    if (!finding.platforms.front().starts_with("macos-"))
    {
        return finding; // the clients for old Macs check no signature
    }

    if (CodeSign::unsealed(copy))
    {
        finding.notes.push_back("It is unsigned. The package seals it so agents notice changes, but names no signer.");
    }
    else if (!CodeSign::unchanged(copy).empty())
    {
        *why = "its signature is broken, so agents would refuse it. Get a fresh copy from its vendor.";

        return std::nullopt;
    }

    return finding;
#endif
}

std::optional<Finding> Recognizer::diskImage(const std::string& path, int depth, std::string* why) const
{
#ifndef __APPLE__
    (void)depth;

    if (const auto type = InstallerSniffer::typeOf(path, "macos-arm64", why); !type)
    {
        return std::nullopt;
    }

    Finding f = named(Kind::DiskImage, "Mac disk image", path);
    f.type = Type::Dmg;
    f.platforms = { "macos-arm64", "macos-x64", "macosx-x86", "macosx-ppc" };

    f.notes.push_back("What is on it can only be looked at on a Mac. It has to hold one signed application.");
    return f;
#else
    const auto into = std::make_shared<base::ScratchDir>();
    DiskImage disk(into->path() + "/image");
    base::Process::Options options;
    options.timeoutMs = 10 * 60 * 1000;
    options.cancelled = m_cancelled;
    *why = disk.open(path, options);
    const auto apps = why->empty() ? disk.applications(why) : std::vector<std::string>();
    const auto packages = why->empty() ? disk.packages(why) : std::vector<std::string>();
    std::optional<Finding> finding;

    if (why->empty() && apps.size() == 1)
    {
        finding = application(disk.folder() + "/" + apps.front(), why);
    }
    else if (why->empty() && apps.empty() && packages.size() == 1)
    {
        const std::string copy = into->path() + "/" + packages.front();
        std::error_code ec;

        fs::copy_file(Fs::path(disk.folder() + "/" + packages.front()), Fs::path(copy), ec);

        if (ec)
        {
            *why = "the package on it cannot be copied";
        }
        else
        {
            finding = lookAt(copy, depth + 1, why);
        }

        if (finding)
        {
            finding->what += ", from a disk image";
            finding->unpacked.push_back(into);
        }
    }
    else if (why->empty())
    {
        *why = apps.empty() && packages.empty()
                   ? "there is no application or package on the disk image"
                   : "there is more than one application or package on the disk image. Open it and choose one.";
    }

    disk.close();

    return ofDiskImage(std::move(finding), path);
#endif
}

#ifdef __APPLE__
std::optional<Finding> Recognizer::ofDiskImage(std::optional<Finding> finding, const std::string& path)
{
    if (!finding || !finding->in(Kind::MacApp))
    {
        return finding;
    }

    if (finding->platforms.front().starts_with("macos-") && CodeSign::unsealed(finding->path))
    {
        return finding; // published as it is, agents would refuse it
    }

    finding->kind = Kind::DiskImage;
    finding->what = "Mac disk image";
    finding->path = path;
    finding->type = Type::Dmg;
    return finding;
}
#endif

} // namespace updraft::packager
