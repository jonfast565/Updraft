#include "MacPackaging.h"

#include "AppBuild.h"
#include "InstallerBuild.h"
#include "PackageScript.h"
#include "Tools.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Process.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using base::Process;
using base::Text;
namespace fs = std::filesystem;

// The wizard executable next to updraftctl (installed layout) or in the build tree's sibling folder.
std::string MacPackaging::defaultStub()
{
    const std::string dir = Process::executableDir();

    if (dir.empty())
    {
        return {};
    }

    for (const std::string& p : { dir + "/updraft-setup", dir + "/../updraft-setup/updraft-setup" })
    {
        if (Tools::isExecutable(p))
        {
            return Tools::clean(p);
        }
    }

    return {};
}

// Reverse DNS: at least two dot-separated labels of letters, digits and '-'.
bool MacPackaging::isBundleId(const std::string& id)
{
    const std::vector<std::string> labels = Text::split(id, '.');

    if (labels.size() < 2)
    {
        return false;
    }

    for (const std::string& l : labels)
    {
        if (l.empty() ||
            l.find_first_not_of("ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-") != std::string::npos)
        {
            return false;
        }
    }

    return true;
}

bool MacPackaging::isAppBundle(const std::string& app)
{
    return app.size() > 4 && app.compare(app.size() - 4, 4, ".app") == 0 && Tools::isFile(app + "/Contents/Info.plist");
}

int MacPackaging::app(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl macapp", "A signable app bundle around the setup wizard");

    line.add({ "output", "dir", "Output app bundle (Name.app)", "", { "o" } })
        .add({ "bundle-id", "id", "CFBundleIdentifier (default: the script's MacBundleId)", "" })
        .add({ "stub", "file", "setup wizard executable (default: updraft-setup next to updraftctl)", "" })
        .add({ "signature", "file", "package signature to bundle (default: PKG.sig when it exists)", "" })
        .add(
        {
            "deploy-tool", "file",
            "macdeployqt, to copy Qt and the Updraft libraries into the app (default: from PATH)", ""
        })
        .add({ "no-deploy", "", "the stub needs no libraries beside it", "" })
        .add(
        {
            "sign-cmd", "cmd", "command that signs the finished app; {file} is its path (default: ad-hoc signature)", ""
        });

    if (!Tools::parse(line, args))
    {
        return Tools::kUsage;
    }

    const std::string pkgPath = line.positional()[0];
    const std::string app = Tools::clean(line.value("output"));

    if (app.size() < 4 || app.compare(app.size() - 4, 4, ".app") != 0)
    {
        return Tools::usage("-o must end in .app");
    }

    const std::string stub = line.isSet("stub") ? line.value("stub") : defaultStub();

    if (stub.empty() || !Tools::isExecutable(stub))
    {
        return Tools::usage("no setup executable found; give --stub");
    }

    const base::ScratchDir work;

    if (!work.isValid())
    {
        return Tools::fail("cannot create a temporary folder");
    }

    const auto script = Tools::readPackage(pkgPath, work.path() + "/pkg");

    if (!script)
    {
        return Tools::kFail;
    }

    const std::string bundleId = line.isSet("bundle-id") ? line.value("bundle-id") : script->macBundleId;

    if (bundleId.empty())
    {
        return Tools::usage(
            "no bundle identifier: add MacBundleId \"com.example.app\" to the script or give --bundle-id");
    }

    if (!isBundleId(bundleId))
    {
        return Tools::usage("'" + bundleId + "' is not a reverse-DNS bundle identifier");
    }

    return AppBuild(line, *script, app, bundleId).run(pkgPath, stub);
}

int MacPackaging::dmg(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl dmg", "A compressed disk image with the app and an Applications link");

    line.add({ "output", "file", "Output disk image", "", { "o" } })
        .add({ "volname", "name", "volume name (default: the app's name)", "" })
        .add({ "sign-cmd", "cmd", "command that signs the image; {file} is its path", "" });

    if (!Tools::parse(line, args))
    {
        return Tools::kUsage;
    }

    const std::string app = Tools::clean(line.positional()[0]);

    if (!isAppBundle(app))
    {
        return Tools::usage(app + " is not an app bundle (make one with updraftctl macapp)");
    }

    const std::string dmg = Tools::clean(line.value("output"));
    const std::string vol = line.isSet("volname") ? line.value("volname") : Fs::utf8(Fs::path(app).stem());
    const base::ScratchDir work;

    if (!work.isValid())
    {
        return Tools::fail("cannot create a temporary folder");
    }

    const std::string stage = work.path() + "/stage";

    Tools::makeDir(stage);

    // ditto keeps the signature, symlinks and extended attributes intact
    if (!Tools::run("/usr/bin/ditto", { app, stage + "/" + Tools::fileName(app) }))
    {
        return Tools::kFail;
    }

    std::error_code ec;

    fs::create_symlink("/Applications", Fs::path(stage + "/Applications"), ec);

    if (ec)
    {
        return Tools::fail("cannot create the Applications link");
    }

    fs::remove(Fs::path(dmg), ec);

    if (!Tools::run("/usr/bin/hdiutil",
                    { "create", "-volname", vol, "-srcfolder", stage, "-fs", "HFS+", "-format", "UDZO", "-ov", dmg }))
    {
        return Tools::kFail;
    }

    if (line.isSet("sign-cmd") && !Tools::runSignCmd(line.value("sign-cmd"), dmg))
    {
        return Tools::kFail;
    }

    std::cout << "wrote " << dmg << " (" << fs::file_size(Fs::path(dmg), ec) << " bytes)\n";
    return AppBuild::kOk;
}

int MacPackaging::pkg(const std::vector<std::string>& args)
{
    CommandLine line("updraftctl pkg", "An Installer package that runs the app silently after copying it");

    line.add({ "output", "file", "Output installer package", "", { "o" } })
        .add({ "identifier", "id", "package identifier (default: the app's bundle id + .pkg)", "" })
        .add({ "set", "assignment", "answer for the silent install, NAME=VALUE (repeatable)", "", {}, true })
        .add({ "sections", "list", "sections to install (comma-separated)", "" })
        .add(
            {
                "agent-config", "file",
                "agent config to place in /Library/Application Support/Updraft/agent.json when there is none (fleet enrollment)",
                ""
            })
        .add({ "sign", "identity", "Developer ID Installer identity for productbuild --sign", "" });

    if (!Tools::parse(line, args))
    {
        return Tools::kUsage;
    }

    const std::string app = Tools::clean(line.positional()[0]);

    if (!isAppBundle(app))
    {
        return Tools::usage(app + " is not an app bundle (make one with updraftctl macapp)");
    }

    return InstallerBuild(line, app).run();
}
