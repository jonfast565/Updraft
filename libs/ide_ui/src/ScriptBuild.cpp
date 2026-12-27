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
    uds::CompileOptions o;

    if (const auto t = uds::Target::parse(platform))
    {
        o.target = *t;
    }

    o.includeRoot = s.folder;
    return o;
}

// The name carries the folder: an !include is looked for beside it.
std::vector<uds::Diagnostic> ScriptBuild::check(const Script& s)
{
    return uds::lintSource(s.name, s.text, options(s, {}));
}

std::string ScriptBuild::fileName(const Script& s, const std::string& platform)
{
    const auto r = uds::compileSource(s.name, s.text, options(s, platform));
    return r.ok() ? r.program->product + "-" + r.program->version + "-" + platform + ".upkg" : std::string();
}

ScriptBuild::Made ScriptBuild::package(const Script& s, const std::string& platform, const std::string& file,
                                       const Host& host)
{
    Made m;
    uds::CompileOptions o = options(s, platform);
    o.payloadDir = s.payload;
    std::error_code ec;

    if (!fs::is_directory(Fs::path(s.payload), ec))
    {
        m.error = "Choose the folder with the files to install.";
        return m;
    }

    const auto r = uds::compileSource(s.name, s.text, o);
    m.diagnostics = r.diagnostics;

    if (!r.ok())
    {
        m.error = "The script has problems.";
        return m;
    }

    if (!host.replace && Fs::existsAny(file))
    {
        m.there = true;
        m.error = "The file is there already.";
        return m;
    }

    std::string why;
    if (!Fs::makeDirs(Fs::utf8(Fs::path(file).parent_path()), &why))
    {
        m.error = "Can't write to that folder: " + why;
        return m;
    }

    const std::string unfinished = file + ".part";
    m.error = write(*r.program, s.payload, unfinished, host).error;

    if (m.ok() && host.commit && !host.commit())
    {
        m.error = "Stopped.";
    }

    if (m.ok())
    {
        fs::rename(Fs::path(unfinished), Fs::path(file), ec);
    }

    if (m.ok() && ec)
    {
        m.error = "Can't write " + file + ": " + ec.message();
    }

    fs::remove(Fs::path(unfinished), ec);
    return m;
}

ScriptBuild::Made ScriptBuild::preview(const Script& s, const std::string& file)
{
    Made m;
    auto r = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));
    m.diagnostics = r.diagnostics;

    if (!r.ok())
    {
        m.error = "The script has problems.";
        return m;
    }

    r.program->requirements.clear();
    r.program->activation = {};
    const base::ScratchDir shown;

    if (!s.payload.empty())
    {
        copyShown(*r.program, s.payload, shown.path());
    }

    m.error = write(*r.program, shown.path(), file, {}).error;
    return m;
}

ScriptBuild::Checked ScriptBuild::checkHere(const Script& s)
{
    Checked c;
    const auto r = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));

    if (!r.ok())
    {
        c.error = "The script has problems.";
        return c;
    }

    c.results = uds::Interpreter::checkRequirements(*r.program, {}, &c.error);
    return c;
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
    Made m;
    pkg::BuildOptions o;
    o.progress = host.progress;

    const auto built = pkg::Package::build(file, { 1, p.product, p.version, p.target }, p.dump(), {}, payload, o);
    if (!built)
    {
        m.error = built.error().message;
    }

    return m;
}

} // namespace updraft::ide_ui
