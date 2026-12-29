#include "MsiFile.h"

#include "updraft/base/Crypto.h"
#include "updraft/base/Environment.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <fstream>

namespace updraft::installers
{

using base::Fs;
using base::Process;
using base::Text;
namespace fs = std::filesystem;

namespace
{

constexpr int kTimeoutMs = 60 * 60 * 1000;

}

std::string MsiFile::tool(const std::string& name)
{
#ifdef _WIN32
    constexpr char kBetween = ';';
    const std::string file = name + ".exe";
    std::string folders;
#else
    constexpr char kBetween = ':';
    const std::string file = name;
    std::string folders = "/opt/homebrew/bin:/usr/local/bin:/usr/bin:"; // an app from the Dock has a short PATH
#endif

    folders += base::Environment::system().value("PATH");

    for (const std::string& folder : Text::split(folders, kBetween))
    {
        std::error_code ec;
        const fs::path at = Fs::path(folder) / Fs::path(file);
        if (at.is_absolute() && fs::is_regular_file(at, ec))
        {
            return Fs::utf8(at);
        }
    }

    return {};
}

std::string MsiFile::gather(const Layout& layout)
{
    std::vector<PackedFile> files = layout.files;
    std::string why;

    PackedFile::sort(&files);

    if (!Fs::makeDirs(sources(), &why))
    {
        return why;
    }

    for (std::size_t i = 0; i < files.size(); ++i)
    {
        if (!files[i].in(PackedFile::Kind::File))
        {
            continue;
        }

        if (why = put(files[i], sources() + "/f" + std::to_string(i)); !why.empty())
        {
            return why;
        }
    }

    if (layout.icon.empty())
    {
        return {};
    }

    m_icon = m_folder + "/app.ico";
    return Fs::writeFileAtomic(m_icon, iconFile(layout.icon), Fs::Access::KeepOrShared, &why) ? std::string() : why;
}

// wixl gets names of ours only; a link does, where the system has them for everybody.
std::string MsiFile::put(const PackedFile& file, const std::string& to) const
{
    std::error_code ec;

    if (m_job.stopped())
    {
        return "cancelled";
    }

    if (!file.source.empty())
    {
        fs::create_symlink(Fs::path(file.source), Fs::path(to), ec);

        if (!ec)
        {
            return {};
        }
    }

    std::ofstream out(Fs::path(to), std::ios::binary | std::ios::trunc);

    const auto keep = [&](std::string_view part)
    {
        out.write(part.data(), std::streamsize(part.size()));
        return bool(out) && !m_job.stopped();
    };

    std::string why = file.read(keep);

    out.close();
    return out ? why : "cannot write " + to;
}

std::string MsiFile::iconFile(const std::string& png)
{
    constexpr std::size_t kStart = 22;
    std::string text("\0\0\1\0\1\0", 6);

    text += std::string("\0\0\0\0\1\0\x20\0", 8); // 256 by 256, which is written as 0

    for (const std::size_t number : { png.size(), kStart })
    {
        for (int i = 0; i < 4; ++i)
        {
            text += char(number >> (8 * i) & 0xff);
        }
    }

    return text + png;
}

std::string MsiFile::run(const std::string& program, const std::vector<std::string>& args, std::string* output) const
{
    Process::Options options;
    options.timeoutMs = kTimeoutMs;
    options.cancelled = m_job.cancelled;
    options.mergeStderr = false;
    options.captureStderr = true;
    options.environment = base::Environment::system();

    // It reads its arguments in the language's encoding
#ifdef __APPLE__
    options.environment->insert("LC_ALL", "en_US.UTF-8");
#else
    options.environment->insert("LC_ALL", "C.UTF-8");
#endif

    const auto told = Process::run(tool(program), args, options);

    if (told.cancelled)
    {
        return "cancelled";
    }

    if (output)
    {
        *output = told.output;
    }

    const std::string said = Text::trimmed(told.errorOutput + told.error);

    return told.ok() ? std::string() : program + " failed" + (said.empty() ? "" : ": " + said);
}

std::string MsiFile::load(const std::string& table, const std::string& rows) const
{
    const std::string file = m_folder + "/" + table + ".idt";
    std::string why;

    return Fs::writeFileAtomic(file, rows, Fs::Access::KeepOrShared, &why)
               ? run("msibuild", { path(), "-i", file }, nullptr)
               : why;
}

std::string MsiFile::fill(const std::string& table, const MsiTexts& texts) const
{
    std::string rows;
    const std::string why = run("msiinfo", { "export", path(), table }, &rows);

    return why.empty() ? load(table, texts.fill(rows)) : why;
}

std::string MsiFile::make(const Layout& layout, const std::string& script, const MsiTexts& texts)
{
    const std::string file = m_folder + "/made.wxs";
    std::string why;

    if (!Fs::writeFileAtomic(file, script, Fs::Access::KeepOrShared, &why))
    {
        return why;
    }

    // It knows no arm64: describe() says that
    if (why = run("wixl", { "-a", "x64", "-o", path(), file }, nullptr); !why.empty())
    {
        return why;
    }

    if (why = load("_ForceCodepage", "\r\n\r\n65001\t_ForceCodepage\r\n"); !why.empty())
    {
        return why;
    }

    std::vector<std::string> tables{ "Property", "Directory", "File" };

    if (layout.offer == Layout::Offer::Menu)
    {
        tables.push_back("Shortcut");
    }

    for (const std::string& table : tables)
    {
        if (why = fill(table, texts); !why.empty())
        {
            return why;
        }
    }

    if (why = layout.offer == Layout::Offer::Terminal ? leavePath() : std::string(); !why.empty())
    {
        return why;
    }

    return describe(layout);
}

// "-" takes the folder out of PATH when the product is removed; wixl leaves it out.
std::string MsiFile::leavePath() const
{
    std::string rows;
    const std::string why = run("msiinfo", { "export", path(), "Environment" }, &rows);

    return why.empty() ? load("Environment", Text::replaceAll(rows, "\t=*PATH\t", "\t=-*PATH\t")) : why;
}

std::string MsiFile::describe(const Layout& layout) const
{
    const std::string kind = layout.platform == "windows-arm64" ? "Arm64;1033" : "x64;1033";
    const std::string hex = Text::upperUnicode(base::Crypto::toHex(base::Crypto::randomBytes(16)));
    const std::string id = "{" + hex.substr(0, 8) + "-" + hex.substr(8, 4) + "-4" + hex.substr(13, 3) + "-A" +
                           hex.substr(17, 3) + "-" + hex.substr(20) + "}";
    if (std::string why = run("msibuild", { path(), "-s", layout.name, layout.publisher, kind, id }, nullptr);
        !why.empty())
    {
        return why;
    }

    // It tells of few failures by itself
    std::string rows;
    std::string why = run("msiinfo", { "export", path(), "Property" }, &rows);

    return why.empty() && !Text::contains(rows, "ProductName\t" + layout.name + "\r\n")
               ? "msibuild did not write the names"
               : why;
}

} // namespace updraft::installers
