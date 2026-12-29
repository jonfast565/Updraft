#include "updraft/installers/LinuxLayout.h"

#include "updraft/base/Text.h"
#include "updraft/installers/LinuxNames.h"

namespace updraft::installers
{

using base::Text;

LinuxContents LinuxLayout::of(const Layout& layout, Kind kind)
{
    LinuxContents out;
    out.name = LinuxNames::package(layout.id);
    out.version = LinuxNames::version(layout.version);
    out.arch = arch(layout.platform, kind);
    out.summary = layout.name;
    out.maintainer = layout.publisher;

    out.files.push_back(PackedFile::folder(layout.folder));

    for (PackedFile file : layout.files)
    {
        file.path = layout.folder + "/" + file.path;
        out.files.push_back(std::move(file));
    }

    const std::string program = layout.folder + "/" + layout.starts;

    if (layout.offer == Layout::Offer::Terminal)
    {
        const std::string name = layout.starts.substr(layout.starts.rfind('/') + 1);

        out.files.push_back(PackedFile::link("/usr/bin/" + name, program));
    }

    if (layout.offer == Layout::Offer::Menu)
    {
        out.files.push_back(
            PackedFile::text("/usr/share/applications/" + out.name + ".desktop", menuEntry(layout, program)));
    }

    if (layout.offer == Layout::Offer::Menu && !layout.icon.empty())
    {
        out.files.push_back(
            PackedFile::text("/usr/share/icons/hicolor/256x256/apps/" + out.name + ".png", layout.icon));
    }

    return out;
}

std::string LinuxLayout::arch(const std::string& platform, Kind kind)
{
    const bool isArm = platform.ends_with("-arm64");

    if (kind == Kind::Deb)
    {
        return isArm ? "arm64" : "amd64";
    }

    return isArm ? "aarch64" : "x86_64";
}

std::string LinuxLayout::menuEntry(const Layout& layout, const std::string& program)
{
    const std::string icon = layout.icon.empty() ? "" : "Icon=" + LinuxNames::package(layout.id) + "\n";

    return "[Desktop Entry]\nType=Application\nName=" + value(layout.name) + "\nExec=" + value(command(program)) +
           "\n" + icon + "Terminal=false\nCategories=Utility;\n";
}

std::string LinuxLayout::command(const std::string& program)
{
    std::string text = "\"";

    for (const char c : program)
    {
        if (c == '"' || c == '`' || c == '$' || c == '\\')
        {
            text += '\\';
        }

        text += c;

        if (c == '%') // else it stands for a file that is opened
        {
            text += '%';
        }
    }

    return text + "\"";
}

std::string LinuxLayout::value(const std::string& text)
{
    return Text::replaceAll(Text::replaceAll(text, "\\", "\\\\"), "\n", " ");
}

} // namespace updraft::installers
