#include "updraft/packager/Packager.h"

#include "InstallScript.h"
#include "LayoutMaker.h"
#include "Payload.h"
#include "SitMaker.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/installers/DebWriter.h"
#include "updraft/installers/FilesImage.h"
#include "updraft/installers/LinuxLayout.h"
#include "updraft/installers/MacInstaller.h"
#include "updraft/installers/MsiWriter.h"
#include "updraft/installers/RpmWriter.h"
#include "updraft/installers/SetupWriter.h"
#include "updraft/mac_apps/AppBundle.h"
#include "updraft/mac_apps/DiskImage.h"
#include "updraft/mac_apps/SigningIdentity.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Package.h"
#include "updraft/packager/Platforms.h"
#include "updraft/publish/ManifestBuilder.h"
#include "updraft/publish/ReleaseFolder.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <filesystem>

namespace updraft::packager
{

using base::Fs;
using base::Json;
using mac_apps::CodeSign;
using Way = Recipe::Way;
namespace fs = std::filesystem;

Packager::Made Packager::failed(std::string why)
{
    Made made;
    made.error = std::move(why);

    return made;
}

std::string Packager::fileName(const Finding& found, const Recipe& recipe)
{
    const std::string made = recipe.ending();
    const std::string ending = made.empty() ? Fs::utf8(Fs::path(found.path).extension()) : made;

    return recipe.product + "-" + recipe.version + "-" + recipe.platform + base::Text::lower(ending);
}

std::string Packager::folderProblem(const std::string& folder)
{
    if (folder.empty())
    {
        return "Choose a folder";
    }

    fs::path at = Fs::path(folder);

    if (!at.is_absolute())
    {
        return "Give a whole path";
    }

    std::error_code ec;

    while (!fs::exists(at, ec) && at.has_parent_path() && at.parent_path() != at)
    {
        at = at.parent_path(); // the rest is made
    }

    if (!fs::exists(at, ec))
    {
        return "There is no such drive";
    }

    return fs::is_directory(at, ec) ? std::string() : Fs::utf8(at.filename()) + " is a file";
}

// Tells about whole percents only: a package has many small pieces.
bool Packager::went(std::int64_t done, std::int64_t total, int* percent) const
{
    if (stopped())
    {
        return false;
    }

    const int now = total > 0 ? int(100 * (double(done) / double(total))) : 100;

    if (m_host.part && now != *percent)
    {
        m_host.part(now / 100.0);
    }

    *percent = now;

    return true;
}

publish::ExternalInput Packager::described(const Finding& found, const Recipe& recipe, const std::string& file)
{
    publish::ExternalInput input;
    input.platform = recipe.platform;
    input.file = file;
    input.installer = recipe.installer(found);

    return input;
}

Packager::Made Packager::save(const Finding& found, const Recipe& recipe, const std::string& file) const
{
    if (const auto problem = recipe.problem(found))
    {
        return failed(problem->text);
    }

    std::error_code ec;

    if (fs::equivalent(Fs::path(file), Fs::path(found.path), ec))
    {
        return failed("That is the file itself. Choose another folder.");
    }

    const std::string folder = Fs::utf8(Fs::path(file).parent_path());
    std::string why;

    if (!Fs::makeDirs(folder, &why))
    {
        return failed("Can't write to that folder: " + why);
    }

    const std::string unfinished = file + ".part";

    why = make(found, recipe, unfinished);

    if (why.empty() && stopped())
    {
        why = "cancelled";
    }

    if (why.empty())
    {
        fs::rename(Fs::path(unfinished), Fs::path(file), ec);
        why = ec ? "cannot write " + file + ": " + ec.message() : std::string();
    }

    fs::remove(Fs::path(unfinished), ec);

    if (!why.empty())
    {
        return failed(why);
    }

    Made made;
    made.folder = folder;
    made.files = { file };

    return made;
}

Packager::Made Packager::build(const Finding& found, const Recipe& recipe, const std::string& folder,
                               bool replace) const
{
    if (const auto problem = recipe.problem(found))
    {
        return failed(problem->text);
    }

    if (std::string why = folderProblem(folder); !why.empty())
    {
        return failed(why);
    }

    const std::string file = folder + "/" + fileName(found, recipe);
    const std::string description = file + ".json";
    const bool vendor = recipe.asVendor();

    std::error_code ec;
    if (fs::equivalent(Fs::path(file), Fs::path(found.path), ec))
    {
        return failed("That is the file itself. Choose another folder.");
    }

    if (!replace && (Fs::existsAny(file) || (vendor && Fs::existsAny(description))))
    {
        Made made = failed(fileName(found, recipe) + " is there already.");
        made.there = true;

        return made;
    }

    Made made = save(found, recipe, file);

    if (!made.ok() || !vendor)
    {
        return made;
    }

    // What "updraftctl release create --external" reads.
    const Json spec = Json()
                          .set("platform", recipe.platform)
                          .set("installer", recipe.installer(found).toJson())
                          .set("file", fileName(found, recipe));
    std::string why;
    if (!Fs::writeFileAtomic(description, spec.dump(4) + "\n", Fs::Access::KeepOrShared, &why))
    {
        return failed(why);
    }

    made.files.push_back(description);
    return made;
}

// The file and what its release says, ready to be signed.
std::string Packager::makeIn(const std::string& folder, const Finding& found, const Recipe& recipe,
                             const std::string& notes, publish::ManifestInput* in, std::string* file) const
{
    *file = folder + "/" + fileName(found, recipe);

    if (std::string why = make(found, recipe, *file); !why.empty())
    {
        return why;
    }

    if (stopped())
    {
        return "cancelled";
    }

    in->product = recipe.product;
    in->version = recipe.version;
    in->notesMarkdown = notes;

    if (recipe.asVendor())
    {
        in->externals.push_back(described(found, recipe, *file));
    }
    else
    {
        in->packages.push_back(*file);
    }

    return {};
}

Packager::Made Packager::release(const Finding& found, const Recipe& recipe, const std::string& updates,
                                 const std::string& key, const std::string& notes) const
{
    if (const auto problem = recipe.problem(found))
    {
        return failed(problem->text);
    }

    if (std::string why = recipe.agentProblem(); !why.empty())
    {
        return failed(why);
    }

    if (std::string why = folderProblem(updates); !why.empty())
    {
        return failed(why);
    }

    const base::ScratchDir work;
    publish::ManifestInput in;

    std::string file;
    if (std::string why = makeIn(work.path(), found, recipe, notes, &in, &file); !why.empty())
    {
        return failed(why);
    }

    step("Approving");

    const auto folder = publish::ReleaseFolder::add(updates, in, key);

    if (!folder)
    {
        return failed(folder.error().message);
    }

    Made made;
    made.folder = *folder;
    made.files = { *folder + "/" + fileName(found, recipe), *folder + "/manifest.json" };

    return made;
}

Packager::Made Packager::toServer(const Finding& found, const Recipe& recipe, const publish::ServerPublisher::Place& to,
                                  const std::string& key, const std::string& notes) const
{
    if (const auto problem = recipe.problem(found))
    {
        return failed(problem->text);
    }

    if (std::string why = recipe.agentProblem(); !why.empty())
    {
        return failed(why);
    }

    if (std::string why = publish::ServerPublisher::problem(to); !why.empty())
    {
        return failed(why);
    }

    const base::ScratchDir work;
    publish::ManifestInput in;
    std::string file;

    if (std::string why = makeIn(work.path(), found, recipe, notes, &in, &file); !why.empty())
    {
        return failed(why);
    }

    step("Approving");

    auto built = publish::ManifestBuilder::build(in, key);

    if (!built)
    {
        return failed(built.error().message);
    }

    step("Uploading");

    const auto progress = [this](std::int64_t sent, std::int64_t all)
    {
        if (m_host.part && all > 0)
        {
            m_host.part(double(sent) / double(all));
        }
    };

    const auto release =
        publish::ServerPublisher(to, { progress, m_host.cancelled }).release(std::move(*built), { file }, key);
    if (!release)
    {
        return failed(release.error().message);
    }

    Made made;
    made.files = { fileName(found, recipe) };

    return made;
}

std::string Packager::make(const Finding& found, const Recipe& recipe, const std::string& file) const
{
    if (stopped())
    {
        return "cancelled";
    }

    if (recipe.way == Way::Package)
    {
        return makePackage(found, recipe, file);
    }

    if (recipe.way == Way::Image)
    {
        return makeImage(found, recipe, file);
    }

    if (recipe.bare())
    {
        return makeBare(found, recipe, file);
    }

    step("Copying");

    std::error_code ec;

    fs::copy_file(Fs::path(found.path), Fs::path(file), fs::copy_options::overwrite_existing, ec);
    return ec ? "cannot copy it: " + ec.message() : std::string();
}

std::string Packager::makePackage(const Finding& found, const Recipe& recipe, const std::string& file) const
{
    const auto target = uds::Target::parse(recipe.platform);

    if (!target)
    {
        return "packages can't be made for " + recipe.platform;
    }

    const base::ScratchDir files;
    std::string only;
    std::string why;

    step("Copying");

    if (why = Payload::gather(found, files.path(), &only, m_host.cancelled); !why.empty())
    {
        return why;
    }

    uds::CompileOptions options;
    options.target = *target;
    options.payloadDir = files.path();
    const auto script = uds::compileSource("install.uds", InstallScript::text(found, recipe, only), options);

    if (!script.ok())
    {
        return "its install script is not right: " +
               (script.diagnostics.empty() ? std::string("unknown") : script.diagnostics.front().toString());
    }

    if (stopped())
    {
        return "cancelled";
    }

    step("Compressing");

    pkg::BuildOptions build;

    if (Platforms::old(recipe.platform))
    {
        build.compression = pkg::BuildOptions::Compression::Gzip;
    }

    int percent = -1;

    build.progress = [&](std::int64_t done, std::int64_t total)
    {
        return went(done, total, &percent);
    };

    const auto built = pkg::Package::build(file, { 1, recipe.product, recipe.version, recipe.platform },
                                           script.program->dump(), {}, files.path(), build);

    return built ? std::string() : built.error().message;
}

std::string Packager::makeBare(const Finding& found, const Recipe& recipe, const std::string& file) const
{
    if (std::string why = recipe.way == Way::MacPackage ? sealed(found, recipe) : std::string(); !why.empty())
    {
        return why;
    }

    installers::Layout layout;

    step("Reading");

    int percent = -1;
    installers::Job job;
    job.cancelled = m_host.cancelled;

    job.progress = [&](std::int64_t done, std::int64_t total)
    {
        went(done, total, &percent);
    };

    if (recipe.way == Way::StuffIt)
    {
        return SitMaker(job).write(found, recipe.name, file);
    }

    std::string why = LayoutMaker::make(found, recipe, m_host.cancelled, &layout);

    if (!why.empty())
    {
        return why;
    }

    step("Compressing");

    using Linux = installers::LinuxLayout;

    switch (recipe.way)
    {
    case Way::MacPackage:
        return installers::MacInstaller::write(layout, file, job);
    case Way::FilesImage:
        why = installers::FilesImage::write(layout, file, job);
        return why.empty() ? signedImage(recipe, file) : why;
    case Way::Setup:
        return installers::SetupWriter::write(layout, file, job);
    case Way::Msi:
        return installers::MsiWriter::write(layout, file, job);
    case Way::Rpm:
        return installers::RpmWriter::write(Linux::of(layout, Linux::Kind::Rpm), file, job);
    default:
        return installers::DebWriter::write(Linux::of(layout, Linux::Kind::Deb), file, job);
    }
}

// Apple silicon starts no program without a signature, be it one without a name.
std::string Packager::sealed(const Finding& found, const Recipe& recipe) const
{
    if (!found.in(Finding::Kind::MacApp) || Platforms::old(recipe.platform) || !CodeSign::unsealed(found.path))
    {
        return {};
    }

    step("Sealing");
    return CodeSign::seal(found.path); // a copy, never the original
}

std::string Packager::signedImage(const Recipe& recipe, const std::string& image)
{
    return recipe.signWith.empty() ? std::string() : mac_apps::SigningIdentity::signImage(image, recipe.signWith);
}

std::string Packager::makeImage(const Finding& found, const Recipe& recipe, const std::string& file) const
{
#ifndef __APPLE__
    (void)found;
    (void)recipe;
    (void)file;
    return "a disk image can only be made on a Mac";
#else
    if (const std::string why = sealed(found, recipe); !why.empty())
    {
        return why;
    }

    step("Making a disk image");

    const base::ScratchDir work;
    base::Process::Options options;
    options.timeoutMs = 60 * 60 * 1000;
    options.cancelled = m_host.cancelled;
    const std::string made = work.path() + "/made.dmg"; // hdiutil insists on the ending

    if (const std::string why = mac_apps::DiskImage::make(found.path, made, work.path(), options); !why.empty())
    {
        return why;
    }

    std::error_code ec;

    fs::copy_file(Fs::path(made), Fs::path(file), fs::copy_options::overwrite_existing, ec);
    return ec ? "cannot write the disk image: " + ec.message() : signedImage(recipe, file);
#endif
}

} // namespace updraft::packager
