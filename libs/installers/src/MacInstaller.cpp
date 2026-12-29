#include "updraft/installers/MacInstaller.h"

#include "MacStage.h"

#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Xml.h"
#include "updraft/mac_apps/Tool.h"

#include <filesystem>

namespace updraft::installers
{

using base::Fs;
using base::Xml;
using base::XmlElement;
using mac_apps::Tool;
namespace fs = std::filesystem;

namespace
{

constexpr int kToolTimeoutMs = 60 * 60 * 1000;
constexpr const char* kPart = "files.pkg";

}

// What Apple's Installer shows and checks: the name, and which Macs it is for.
std::string MacInstaller::distribution(const Layout& layout, std::string* why)
{
    const bool isIntel = layout.platform == "macos-x64";

    XmlElement root;
    root.name = "installer-gui-script";

    root.set("minSpecVersion", "2");
    root.add("title", layout.name);
    root.add("options")
        .set("customize", "never")
        .set("require-scripts", "false")
        .set("hostArchitectures", isIntel || layout.everyMac ? "x86_64,arm64" : "arm64");
    root.add("domains")
        .set("enable_anywhere", "false")
        .set("enable_currentUserHome", "false")
        .set("enable_localSystem", "true");
    root.add("choices-outline").add("line").set("choice", "all");
    root.add("choice").set("id", "all").add("pkg-ref").set("id", layout.id);
    root.add("pkg-ref", kPart).set("id", layout.id).set("version", layout.version);

    return Xml::write(root, why);
}

std::string MacInstaller::write(const Layout& layout, const std::string& file, const Job& job)
{
#ifndef __APPLE__
    (void)layout;
    (void)file;
    (void)job;
    return "a .pkg can only be made on a Mac";
#else
    const base::ScratchDir work;
    const std::string root = work.path() + "/root";
    const std::string made = work.path() + "/made.pkg";
    std::string why = MacStage(layout, job).install(root);
    const std::string distributed = why.empty() ? distribution(layout, &why) : std::string();

    // No bundle is named in it: Installer would look for the same application elsewhere and replace that one
    const std::string bundles = "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n<plist version=\"1.0\"><array/></plist>\n";
    if (!why.empty() || !Fs::writeFileAtomic(work.path() + "/bundles.plist", bundles, Fs::Access::KeepOrShared, &why) ||
        !Fs::writeFileAtomic(work.path() + "/about.xml", distributed, Fs::Access::KeepOrShared, &why))
    {
        return why;
    }

    base::Process::Options options;
    options.timeoutMs = kToolTimeoutMs;
    options.cancelled = job.cancelled;

    why = Tool::run("/usr/bin/pkgbuild",
                    {
                        "--quiet", "--root", root, "--component-plist", work.path() + "/bundles.plist",
                        "--install-location", "/", "--identifier", layout.id, "--version", layout.version,
                        work.path() + "/" + kPart
                    },
                    "Apple's pkgbuild failed", options);

    if (!why.empty())
    {
        return why;
    }

    std::vector<std::string> arguments
    {
        "--quiet", "--distribution", work.path() + "/about.xml", "--package-path", work.path()
    };

    if (!layout.signWith.empty())
    {
        arguments.insert(arguments.end(), { "--sign", layout.signWith });
    }

    arguments.push_back(made);

    if (why = Tool::run("/usr/bin/productbuild", arguments, "Apple's productbuild failed", options); !why.empty())
    {
        return why;
    }

    std::error_code ec;

    fs::copy_file(Fs::path(made), Fs::path(file), fs::copy_options::overwrite_existing, ec);
    return ec ? "cannot write " + file + ": " + ec.message() : std::string();
#endif
}

} // namespace updraft::installers
