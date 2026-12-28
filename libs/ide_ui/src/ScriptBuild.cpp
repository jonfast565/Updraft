#include "updraft/ide_ui/ScriptBuild.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/package/BuildOptions.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include <filesystem>

namespace updraft::ide_ui
{

using base::Fs;
namespace fs = std::filesystem;

uds::CompileOptions ScriptBuild::options(const Script& s, const std::string& platform)
{
    uds::CompileOptions options;

    if (const auto target = uds::Target::parse(platform))
    {
        options.target = *target;
    }

    options.includeRoot = s.folder;
    return options;
}

// The name carries the folder: an !include is looked for beside it.
std::vector<uds::Diagnostic> ScriptBuild::check(const Script& s)
{
    return uds::lintSource(s.name, s.text, options(s, {}));
}

std::string ScriptBuild::fileName(const Script& s, const std::string& platform)
{
    const auto compiled = uds::compileSource(s.name, s.text, options(s, platform));

    return compiled.ok() ? compiled.program->product + "-" + compiled.program->version + "-" + platform + ".upkg"
                         : std::string();
}

ScriptBuild::Made ScriptBuild::package(const Script& s, const std::string& platform, const std::string& file,
                                       const Host& host)
{
    Made made;
    uds::CompileOptions compileOptions = options(s, platform);
    compileOptions.payloadDir = s.payload;
    std::error_code ec;

    if (!fs::is_directory(Fs::path(s.payload), ec))
    {
        made.error = "Choose the folder with the files to install.";
        return made;
    }

    const auto compiled = uds::compileSource(s.name, s.text, compileOptions);

    made.diagnostics = compiled.diagnostics;

    if (!compiled.ok())
    {
        made.error = "The script has problems.";
        return made;
    }

    if (!host.replace && Fs::existsAny(file))
    {
        made.there = true;
        made.error = "The file is there already.";
        return made;
    }

    std::string why;
    if (!Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path()), &why))
    {
        made.error = "Can't write to that folder: " + why;
        return made;
    }

    const std::string unfinished = file + ".part";

    made.error = write(*compiled.program, s.payload, unfinished, host).error;

    if (made.ok() && host.commit && !host.commit())
    {
        made.error = "Stopped.";
    }

    if (made.ok())
    {
        fs::rename(Fs::path(unfinished), Fs::path(file), ec);
    }

    if (made.ok() && ec)
    {
        made.error = "Can't write " + file + ": " + ec.message();
    }

    fs::remove(Fs::path(unfinished), ec);
    return made;
}

ScriptBuild::Made ScriptBuild::preview(const Script& s, const std::string& file)
{
    Made made;
    auto compiled = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));
    made.diagnostics = compiled.diagnostics;

    if (!compiled.ok())
    {
        made.error = "The script has problems.";
        return made;
    }

    compiled.program->requirements.clear();
    compiled.program->activation = {};

    const base::ScratchDir shown;

    if (!s.payload.empty())
    {
        copyShown(*compiled.program, s.payload, shown.path());
    }

    made.error = write(*compiled.program, shown.path(), file, {}).error;
    return made;
}

ScriptBuild::Checked ScriptBuild::checkHere(const Script& s)
{
    Checked checked;
    const auto compiled = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));

    if (!compiled.ok())
    {
        checked.error = "The script has problems.";
        return checked;
    }

    checked.results = uds::Interpreter::checkRequirements(*compiled.program, {}, &checked.error);
    return checked;
}

void ScriptBuild::copyShown(const uds::Program& p, const std::string& from, const std::string& to)
{
    std::vector<std::string> files = { p.wizardIcon, p.wizardImage };

    for (const uds::PageIR& page : p.pages)
    {
        if (page.type == "license" && !page.args.empty())
        {
            files.push_back(page.args.front());
        }
    }

    std::error_code ec;
    const fs::path root = fs::weakly_canonical(Fs::path(from), ec);
    for (const std::string& f : files)
    {
        if (f.empty())
        {
            continue;
        }

        const fs::path source = fs::weakly_canonical(root / Fs::path(f), ec);
        const fs::path inside = source.lexically_relative(root);

        if (inside.empty() || *inside.begin() == ".." || !fs::is_regular_file(source, ec))
        {
            continue;
        }

        fs::create_directories((Fs::path(to) / inside).parent_path(), ec);
        fs::copy_file(source, Fs::path(to) / inside, fs::copy_options::overwrite_existing, ec);
    }
}

ScriptBuild::Made ScriptBuild::write(const uds::Program& p, const std::string& payload, const std::string& file,
                                     const Host& host)
{
    Made made;
    pkg::BuildOptions options;
    options.progress = host.progress;

    const auto built = pkg::Package::build(file, { 1, p.product, p.version, p.target }, p.dump(), {}, payload, options);
    if (!built)
    {
        made.error = built.error().message;
    }

    return made;
}

} // namespace updraft::ide_ui
