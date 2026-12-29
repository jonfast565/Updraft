#include "updraft/packager/InstallerSniffer.h"

#include "updraft/base/Fs.h"
#include "updraft/base/Text.h"
#include "updraft/installers/OwnSetup.h"
#include "updraft/mac_apps/DiskImage.h"

namespace updraft::packager
{

using base::Fs;
using base::Text;
using Type = InstallerSpec::Type;

std::optional<Type> InstallerSniffer::typeOf(const std::string& file, const std::string& platform, std::string* why)
{
    const std::string name = Fs::utf8(Fs::path(file).filename());
    const std::string ext = Text::lower(Fs::utf8(Fs::path(file).extension()));
    const auto head = Fs::readPrefix(file, 8 << 20);

    if (!head)
    {
        *why = "cannot read " + file;

        return std::nullopt;
    }

    if (ext == ".msi" && head->starts_with("\xD0\xCF\x11\xE0\xA1\xB1\x1A\xE1"))
    {
        return Type::Msi;
    }

    if (ext == ".pkg" && head->starts_with("xar!"))
    {
        return Type::Pkg;
    }

    if (ext == ".dmg")
    {
        return ofDiskImage(file, platform, why);
    }

    if (ext == ".sit")
    {
        return ofOldArchive(platform, why);
    }

    if (ext == ".exe" && installers::OwnSetup::read(file))
    {
        return Type::Custom;
    }

    if (ext == ".exe" && Text::contains(*head, "Inno Setup Setup Data"))
    {
        return Type::Inno;
    }

    if (ext == ".exe" && Text::contains(*head, "NullsoftInst"))
    {
        return Type::Nsis;
    }

    const bool script = ext == ".applescript" || ext == ".sh" || ext == ".bat" || ext == ".cmd";
    if (script && head->find('\0') == std::string::npos)
    {
        return Type::Custom;
    }

    *why =
        "cannot tell what kind of installer " + name + " is; say --type (msi, nsis, inno, pkg, dmg, qtifw or custom)";

    return std::nullopt;
}

// The agent copies the application out itself; so does the small client for old Macs, which knows it as "custom".
std::optional<Type> InstallerSniffer::ofDiskImage(const std::string& file, const std::string& platform,
                                                  std::string* why)
{
    if (platform.starts_with("macosx-"))
    {
        return Type::Custom;
    }

    if (!platform.starts_with("macos-"))
    {
        *why = ".dmg files can be published for macos-arm64, macos-x64, macosx-ppc and macosx-x86 only";

        return std::nullopt;
    }

    if (mac_apps::DiskImage::encrypted(file))
    {
        *why = "the disk image is encrypted, and nobody will be there to give the password";

        return std::nullopt;
    }

    if (!mac_apps::DiskImage::looksLikeOne(file))
    {
        *why = Fs::utf8(Fs::path(file).filename()) + " does not look like a disk image; say --type dmg if it is one";

        return std::nullopt;
    }

    return Type::Dmg;
}

std::optional<Type> InstallerSniffer::ofOldArchive(const std::string& platform, std::string* why)
{
    if (platform.starts_with("macosx-") || platform.starts_with("macos9-"))
    {
        return Type::Custom;
    }

    *why = ".sit files can be published for macos9-ppc, macos9-m68k, macosx-ppc and macosx-x86 only";

    return std::nullopt;
}

} // namespace updraft::packager
