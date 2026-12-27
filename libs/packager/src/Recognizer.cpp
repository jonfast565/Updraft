#include "updraft/packager/Recognizer.h"

#include "Archive.h"
#include "updraft/packager/PackageFacts.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/packager/AppPicture.h"
#include "updraft/mac_apps/Tool.h"
#include "updraft/package/Package.h"
#include "updraft/packager/FileName.h"
#include "updraft/packager/InstallerSniffer.h"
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

std::string nameOf(const std::string& path)
{
    return Fs::utf8(Fs::path(path).filename());
}

std::string endingOf(const std::string& path)
{
    return Text::lower(Fs::utf8(Fs::path(path).extension()));
}

bool soundsLikeSetup(const std::string& file)
{
    const std::string lower = Text::lower(nameOf(file));
    return Text::contains(lower, "setup") || Text::contains(lower, "install");
}

// Setup programs that are not called one. What wraps the product says its own name and version, not the product's.
struct SetupMaker
{
    const char* what;
    std::vector<std::string> quiet;
    bool namesItself = false;

    static std::optional<SetupMaker> of(const std::string& path, const Program& p)
    {
        const std::string says = Text::lower(p.name + " " + p.company);

        if (Text::contains(Fs::readPrefix(path, 4096).value_or(""), ".wixburn"))
        {
            return SetupMaker
            {
                "WiX setup program",
                { "/quiet", "/norestart" }
            };
        }

        if (Text::contains(says, "installshield"))
        {
            return SetupMaker
            {
                "InstallShield setup program",
                {},
                true
            };
        }

        const auto wraps = [&says](const char* s)
        {
            return Text::contains(says, s);
        };

        if (std::ranges::any_of(std::vector<const char*>{ "self-extract", "cabinet", "winzip", "wextract", "sfx" },
                                wraps))
        {
            return SetupMaker
            {
                "Self-extracting program",
                {},
                true
            };
        }

        return soundsLikeSetup(path) ? std::optional(SetupMaker
        {
            "Setup program",
            {}
        }) : std::nullopt;
    }
};

std::string tooMuch(const std::string& folder)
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

} // namespace

Finding Recognizer::named(Kind kind, const std::string& what, const std::string& path)
{
    Finding f;
    f.kind = kind;
    f.what = what;
    f.path = path;
    return f;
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

    const FileName::Version v = FileName::version(f->version);

    if (v.cut)
    {
        f->notes.push_back("Its version is " + f->version + ". Releases have three numbers, so the rest is left out.");
    }

    f->version = v.text;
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
    auto f = fs::is_directory(Fs::path(path), ec) ? folder(path, why) : file(path, depth, why);

    if (!f)
    {
        return f;
    }

    // What it does not say itself, the name may: first that of what was found, then those of what it was found in.
    const FileName::Parts said = FileName::split(nameOf(path));

    if (f->name.empty())
    {
        f->name = said.name;
    }

    if (f->version.empty() && !FileName::version(said.version).text.empty())
    {
        f->version = said.version;
        f->guessed = true;
    }

    return f;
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
        Finding f = named(Kind::OldArchive, "StuffIt archive", path);
        f.type = Type::Custom;
        f.platforms = { "macos9-ppc", "macos9-m68k", "macosx-ppc", "macosx-x86" };
        return f;
    }

    if (auto f = byEnding(path, ending))
    {
        return f;
    }

    std::string unknown;
    if (const auto type = InstallerSniffer::typeOf(path, {}, &unknown))
    {
        return installer(path, *type);
    }

    if (auto f = program(path))
    {
        return f;
    }

    Finding f = named(Kind::File, "File", path);
    f.platforms = Platforms::of({ "macos", "windows", "linux" });
    return f;
}

std::optional<Finding> Recognizer::byEnding(const std::string& path, const std::string& ending)
{
    struct Known
    {
        Kind kind;
        const char* what;
        std::vector<std::string> systems, old;
    };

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

    const auto it = table.find(ending);

    if (it == table.end())
    {
        return std::nullopt;
    }

    const Known& k = it->second;

    if (k.kind == Kind::Script && Fs::readPrefix(path, 1 << 20).value_or("").find('\0') != std::string::npos)
    {
        return std::nullopt; // only called one
    }

    Finding f = named(k.kind, k.what, path);
    f.platforms = Platforms::of(k.systems);
    f.platforms.insert(f.platforms.end(), k.old.begin(), k.old.end());

    if (k.kind == Kind::Script)
    {
        f.type = Type::Custom;
    }

    const std::string arch = FileName::split(nameOf(path)).arch;
    if (k.kind == Kind::LinuxPackage && !arch.empty())
    {
        f.platforms = { "linux-" + arch };
    }

    return f;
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

    Finding f = named(Kind::Installer, what.at(type), path);
    f.type = type;

    if (type == Type::Pkg)
    {
        const PackageFacts facts = PackageFacts::read(path);
        f.name = facts.name;
        f.version = facts.version;
        f.signer = CodeSign::signer(path);
        f.platforms = { "macos-arm64", "macos-x64" };
        return f;
    }

    f.program = Program::read(path);
    f.picture = AppPicture::of(path);

    if (f.program)
    {
        f.name = f.program->name;
        f.version = f.program->version;
        f.company = f.program->company;
    }

    const bool arm = f.program && f.program->runsOn("arm64");
    f.platforms =
        arm ? std::vector<std::string>{ "windows-arm64" } : std::vector<std::string>{ "windows-x64", "windows-arm64" };

    if (type != Type::Msi && f.program && f.program->runsOn("x86"))
    {
        f.platforms.push_back("windows9x-x86");
    }

    return f;
}

std::optional<Finding> Recognizer::program(const std::string& path)
{
    auto p = Program::read(path);

    if (!p)
    {
        return std::nullopt;
    }

    if (const auto maker = p->os == "windows" ? SetupMaker::of(path, *p) : std::nullopt)
    {
        Finding f = installer(path, Type::Custom);
        f.what = maker->what;
        f.quiet = maker->quiet;

        if (maker->namesItself)
        {
            f.name.clear();
            f.version.clear();
            f.company.clear();
        }

        return f;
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

    Finding f = named(Kind::Program, p->os == "linux" && p->windowed ? "AppImage" : what.at(p->os), path);
    f.type = Type::Custom;
    f.name = p->name;
    f.version = p->version;
    f.company = p->company;

    for (const char* arch : { "arm64", "x64" })
    {
        if (p->runsOn(arch))
        {
            f.platforms.push_back(p->os + "-" + arch);
        }
    }

    if (p->os == "windows" && p->runsOn("x86"))
    {
        f.platforms = { "windows-x64", "windows-arm64", "windows9x-x86" };
    }

    if (p->os == "macos" && p->runsOn("x86"))
    {
        f.platforms.push_back("macosx-x86");
    }

    if (p->os == "macos" && p->runsOn("ppc"))
    {
        f.platforms.push_back("macosx-ppc");
    }

    if (f.platforms.empty())
    {
        return std::nullopt;
    }

    if (p->os == "macos")
    {
        f.signer = CodeSign::signer(path);
    }

    f.picture = AppPicture::of(path);
    f.program = std::move(p);
    return f;
}

std::optional<Finding> Recognizer::updraftPackage(const std::string& path, std::string* why) const
{
    const auto p = pkg::Package::inspect(path);

    if (!p)
    {
        *why = "it is not an Updraft package that can be read: " + p.error().message;
        return std::nullopt;
    }

    Finding f = named(Kind::UpdraftPackage, "Updraft package", path);
    f.name = p->info.product;
    f.version = p->info.version;
    f.platforms = { p->info.platform };
    return f;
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

    Finding f = named(Kind::Folder, "Folder", path);
    f.starters = startersIn(path);
    f.platforms = Platforms::of({ "macos", "windows", "linux" });
    return f;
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
    std::ranges::stable_partition(found, soundsLikeSetup);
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
    const std::string copy = into->path() + "/" + nameOf(path);
    base::Process::Options o;
    o.timeoutMs = 30 * 60 * 1000;
    o.cancelled = m_cancelled;
    *why = mac_apps::Tool::run("/usr/bin/ditto", { "--noqtn", "--noacl", path, copy }, "it cannot be copied", o);

    if (!why->empty())
    {
        return std::nullopt;
    }

    if (!AppBundle::read(copy) || !AppBundle::dropFinderNotes(copy))
    {
        *why = "it is not a complete application";
        return std::nullopt;
    }

    Finding f = named(Kind::MacApp, "Mac application", copy);
    f.unpacked.push_back(into);
    describeApplication(&f, copy);

    if (f.platforms.empty())
    {
        *why = "it is not made for a Mac this knows";
        return std::nullopt;
    }

    if (!f.platforms.front().starts_with("macos-"))
    {
        return f; // the clients for old Macs check no signature
    }

    if (CodeSign::unsealed(copy))
    {
        f.notes.push_back("It is unsigned. The package seals it so agents notice changes, but names no signer.");
    }
    else if (!CodeSign::unchanged(copy).empty())
    {
        *why = "its signature is broken, so agents would refuse it. Get a fresh copy from its vendor.";
        return std::nullopt;
    }

    return f;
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
    base::Process::Options o;
    o.timeoutMs = 10 * 60 * 1000;
    o.cancelled = m_cancelled;
    *why = disk.open(path, o);
    const auto apps = why->empty() ? disk.applications(why) : std::vector<std::string>();
    const auto packages = why->empty() ? disk.packages(why) : std::vector<std::string>();
    std::optional<Finding> f;

    if (why->empty() && apps.size() == 1)
    {
        f = application(disk.folder() + "/" + apps.front(), why);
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
            f = lookAt(copy, depth + 1, why);
        }

        if (f)
        {
            f->what += ", from a disk image";
            f->unpacked.push_back(into);
        }
    }
    else if (why->empty())
    {
        *why = apps.empty() && packages.empty()
                   ? "there is no application or package on the disk image"
                   : "there is more than one application or package on the disk image. Open it and choose one.";
    }

    disk.close();

    if (!f || !f->in(Kind::MacApp))
    {
        return f;
    }

    if (f->platforms.front().starts_with("macos-") && CodeSign::unsealed(f->path))
    {
        return f; // published as it is, agents would refuse it
    }

    f->kind = Kind::DiskImage;
    f->what = "Mac disk image";
    f->path = path;
    f->type = Type::Dmg;
    return f;
#endif
}

} // namespace updraft::packager
