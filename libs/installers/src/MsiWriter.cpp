#include "updraft/installers/MsiWriter.h"

#include "MsiFile.h"
#include "MsiScript.h"
#include "WindowsNames.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Version.h"

#include <algorithm>
#include <filesystem>
#include <vector>

namespace updraft::installers
{

using base::Fs;
namespace fs = std::filesystem;

namespace
{

constexpr std::size_t kMostFiles = 32767; // a file's place in the cabinet is a short number

}

std::string MsiWriter::missing()
{
    const std::vector<std::string> tools{ "wixl", "msibuild", "msiinfo" };

    const auto isMissing = [](const std::string& name)
    {
        return MsiFile::tool(name).empty();
    };

    if (std::ranges::none_of(tools, isMissing))
    {
        return {};
    }

#ifdef __APPLE__
    return "Needs msitools: brew install msitools";
#else
    return "Needs the programs wixl and msibuild of msitools";
#endif
}

std::string MsiWriter::versionProblem(const std::string& version)
{
    const auto parsed = base::Version::parse(version);

    if (!parsed)
    {
        return "Use three numbers, like 1.2.0";
    }

    if (parsed->isPreRelease() || !parsed->build().empty())
    {
        return "An .msi takes three numbers only, like 1.2.0";
    }

    return parsed->major() > 255 || parsed->minor() > 255 || parsed->patch() > 65535
               ? "An .msi takes at most 255.255.65535"
               : "";
}

std::string MsiWriter::write(const Layout& layout, const std::string& file, const Job& job)
{
    std::string why = missing().empty() ? versionProblem(layout.version) : missing();

    if (why.empty())
    {
        why = WindowsNames::problem(layout.files);
    }

    if (why.empty() && (PackedFile::total(layout.files) > kLargest || layout.files.size() > kMostFiles))
    {
        why = "an .msi takes at most 2 GB and 32,767 files";
    }

    if (!why.empty())
    {
        return why;
    }

    const base::ScratchDir work;
    MsiFile msi(work.path(), job);
    MsiTexts texts;

    if (why = msi.gather(layout); !why.empty())
    {
        return why;
    }

    const std::string script = MsiScript(layout, &texts).write(msi.sources(), msi.icon(), &why);
    if (why.empty())
    {
        why = msi.make(layout, script, texts);
    }

    if (!why.empty())
    {
        return why;
    }

    std::error_code ec;

    fs::copy_file(Fs::path(msi.path()), Fs::path(file), fs::copy_options::overwrite_existing, ec);
    return ec ? "cannot write " + file + ": " + ec.message() : std::string();
}

} // namespace updraft::installers
