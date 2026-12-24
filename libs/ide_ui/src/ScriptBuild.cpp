#include "updraft/ide_ui/ScriptBuild.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Platform.h"
#include "updraft/package/Package.h"

#include <filesystem>

namespace updraft::ide_ui {

using base::Fs;
namespace fs = std::filesystem;

uds::CompileOptions ScriptBuild::options(const Script &s, const std::string &platform)
{
    uds::CompileOptions o;
    if (const auto t = uds::Target::parse(platform)) o.target = *t;
    o.includeRoot = s.folder;
    return o;
}

// The name carries the folder: an !include is looked for beside it.
std::vector<uds::Diagnostic> ScriptBuild::check(const Script &s) { return uds::lintSource(s.name, s.text, options(s, {})); }

ScriptBuild::Made ScriptBuild::package(const Script &s, const std::string &platform, const std::string &file)
{
    Made m;
    uds::CompileOptions o = options(s, platform);
    o.payloadDir = s.payload;
    std::error_code ec;
    if (!fs::is_directory(Fs::path(s.payload), ec)) { m.error = "Choose the folder with the files to install."; return m; }
    const auto r = uds::compileSource(s.name, s.text, o);
    m.diagnostics = r.diagnostics;
    if (!r.ok()) { m.error = "The script has problems."; return m; }
    const std::string unfinished = file + ".part";
    Made w = write(*r.program, s.payload, unfinished);
    if (w.ok()) fs::rename(Fs::path(unfinished), Fs::path(file), ec);
    if (w.ok() && ec) w.error = "Can't write " + file + ": " + ec.message();
    fs::remove(Fs::path(unfinished), ec);
    m.error = w.error;
    return m;
}

ScriptBuild::Made ScriptBuild::preview(const Script &s, const std::string &file)
{
    Made m;
    auto r = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));
    m.diagnostics = r.diagnostics;
    if (!r.ok()) { m.error = "The script has problems."; return m; }
    r.program->requirements.clear();
    r.program->activation = {};
    const base::ScratchDir shown;
    if (!s.payload.empty()) copyShown(*r.program, s.payload, shown.path());
    m.error = write(*r.program, shown.path(), file).error;
    return m;
}

ScriptBuild::Checked ScriptBuild::checkHere(const Script &s)
{
    Checked c;
    const auto r = uds::compileSource(s.name, s.text, options(s, base::Platform::currentPlatformId()));
    if (!r.ok()) { c.error = "The script has problems."; return c; }
    c.results = uds::Interpreter::checkRequirements(*r.program, {}, &c.error);
    return c;
}

void ScriptBuild::copyShown(const uds::Program &p, const std::string &from, const std::string &to)
{
    std::vector<std::string> files = {p.wizardIcon, p.wizardImage};
    for (const uds::PageIR &page : p.pages) if (page.type == "license" && !page.args.empty()) files.push_back(page.args.front());
    std::error_code ec;
    const fs::path root = fs::weakly_canonical(Fs::path(from), ec);
    for (const std::string &f : files) {
        if (f.empty()) continue;
        const fs::path source = fs::weakly_canonical(root / Fs::path(f), ec), inside = source.lexically_relative(root);
        if (inside.empty() || *inside.begin() == ".." || !fs::is_regular_file(source, ec)) continue;
        fs::create_directories((Fs::path(to) / inside).parent_path(), ec);
        fs::copy_file(source, Fs::path(to) / inside, fs::copy_options::overwrite_existing, ec);
    }
}

ScriptBuild::Made ScriptBuild::write(const uds::Program &p, const std::string &payload, const std::string &file)
{
    Made m;
    const auto built = pkg::Package::build(file, {1, p.product, p.version, p.target}, p.dump(), {}, payload);
    if (!built) m.error = built.error().message;
    return m;
}

} // namespace updraft::ide_ui
