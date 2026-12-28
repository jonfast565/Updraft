#include "InstallScript.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/packager/Platforms.h"

#include <map>

namespace updraft::packager
{

using base::Text;
using Kind = Finding::Kind;

std::string InstallScript::text(const Finding& found, const Recipe& recipe, const std::string& file)
{
    const std::string os = Platforms::os(recipe.platform);
    const bool leftBehind = found.in(Kind::Script) || found.in(Kind::LinuxPackage);
    const std::string folder = recipe.folder.empty() ? (leftBehind ? "$PROGRAMDATA/" : "$APPDIR/") + quoted(recipe.name)
                                                     : quoted(Text::replaceAll(recipe.folder, "\\", "/"));
    std::string text = "Product \"" + recipe.product + "\"\nName \"" + recipe.name + "\"\nVersion \"" + recipe.version +
                       "\"\n"
                       "InstallDir \"" +
                       folder +
                       "\"\nRequestExecutionLevel admin\n\n"
                       "Section \"Files\" FILES /required\n  SetOutPath \"$INSTDIR\"\n  File /r \"*\"\n";

    const bool runs = !file.empty() && (found.in(Kind::Program) || found.in(Kind::Installer) || found.in(Kind::Script));
    if (runs && os != "windows")
    {
        text += "  Chmod \"$INSTDIR/" + quoted(file) + "\" 755\n"; // a download has lost it
    }

    const std::string where = recipe.offer && !file.empty() ? Recipe::offeredIn(found, recipe.platform) : std::string();
    if (!where.empty())
    {
        text += offer(recipe, where, file);
    }

    if (!recipe.start.empty())
    {
        text += started(found, recipe);
    }

    return text + "SectionEnd\n";
}

std::string InstallScript::quoted(const std::string& text)
{
    return Text::replaceAll(Text::replaceAll(text, "$", "$$"), "\"", "$\\\"");
}

std::string InstallScript::offer(const Recipe& recipe, const std::string& where, const std::string& file)
{
    if (where == "PATH")
    {
        return "  EnvPathAppend system \"$INSTDIR\"\n";
    }

    const std::string ending = Platforms::os(recipe.platform) == "windows" ? ".lnk" : "";

    return "  CreateShortcut \"$SMPROGRAMS/" + quoted(recipe.name) + ending + "\" \"$INSTDIR/" + quoted(file) + "\"\n";
}

std::string InstallScript::started(const Finding& found, const Recipe& recipe)
{
    const std::string os = Platforms::os(recipe.platform);
    const std::string file = found.in(Kind::Folder) ? found.path + "/" + recipe.start : found.path;
    const bool ownInterpreter = base::Fs::readPrefix(file, 2).value_or("") == "#!";
    std::string text = "  DetailPrint \"Running " + quoted(recipe.start) + "\"\n";

    if (os != "windows")
    {
        text += "  Chmod \"$INSTDIR/" + quoted(recipe.start) + "\" 755\n";
    }

    text += "  ExecWait \"" + command(os, recipe.start, recipe.arguments, ownInterpreter) + "\" $0 /timeout 3600000\n";
    text += os == "windows" ? "  ${If} $0 != 0 && $0 != 3010\n"
                            : "  ${If} $0 != 0\n"; // 3010: it worked, and Windows has to restart
    return text + "    Abort \"" + quoted(recipe.start) + " ended with code $0\"\n  ${EndIf}\n";
}

// What starts a file by its ending; everything else starts by itself.
std::string InstallScript::command(const std::string& os, const std::string& file,
                                   const std::vector<std::string>& arguments, bool ownInterpreter)
{
    struct Starter
    {
        const char* before;
        const char* after;
    };

    static const std::map<std::string, Starter> table =
    {
        {
            ".applescript",
            { "/usr/bin/osascript ", "" }
        },
        {
            ".ps1",
            { "powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File ", "" }
        },
        {
            ".msi",
            { "msiexec.exe /i ", " /qn /norestart" }
        },
        {
            ".pkg",
            { "/usr/sbin/installer -pkg ", " -target /" }
        },
        {
            ".deb",
            { "/usr/bin/dpkg --install ", "" }
        },
        {
            ".rpm",
            { "rpm --upgrade --replacepkgs ", "" }
        },
        {
            ".sh",
            { "/bin/sh ", "" }
        },
        {
            ".command",
            { "/bin/sh ", "" }
        },
    };

    const char* q = "$\\\"";
    const auto it = table.find(Text::lower(base::Fs::utf8(base::Fs::path(file).extension())));
    const bool alone = it == table.end() || (ownInterpreter && os != "windows");
    std::string line = (alone ? std::string() : it->second.before) + q + "$INSTDIR" + (os == "windows" ? "\\" : "/") +
                       quoted(file) + q;

    if (!alone)
    {
        line += it->second.after;
    }

    for (const std::string& a : arguments)
    {
        line += std::string(" ") + q + quoted(a) + q;
    }

    return line;
}

} // namespace updraft::packager
