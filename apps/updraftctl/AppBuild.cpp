#include "AppBuild.h"

#include "PackageScript.h"
#include "Tools.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Process.h"
#include "updraft/base/Sha256.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

std::string AppBuild::infoPlist(const PackageScript& p, const std::string& bundleId, const std::string& exe, bool icon,
                                std::string* error)
{
    const std::string version = p.version.empty() ? "1.0" : p.version;
    const std::string name = (p.name.empty() ? p.product : p.name) + " Setup";
    base::Plist::Dict dict
    {
        {
            "CFBundleDevelopmentRegion",
            "en"
        },
        {
            "CFBundleDisplayName",
            name
        },
        {
            "CFBundleExecutable",
            exe
        },
        {
            "CFBundleIdentifier",
            bundleId
        },
        {
            "CFBundleInfoDictionaryVersion",
            "6.0"
        },
        {
            "CFBundleName",
            name
        },
        {
            "CFBundlePackageType",
            "APPL"
        },
        {
            "CFBundleShortVersionString",
            version
        },
        {
            "CFBundleVersion",
            version
        },
        {
            "LSMinimumSystemVersion",
            "12.0"
        },
        {
            "NSHighResolutionCapable",
            base::Plist::boolean(true)
        },
        {
            "NSPrincipalClass",
            "NSApplication"
        }
    };

    if (icon)
    {
        dict.emplace_back("CFBundleIconFile", "AppIcon");
    }

    return base::Plist(std::move(dict)).toXml(error);
}

int AppBuild::run(const std::string& pkgPath, const std::string& stub)
{
    std::error_code ec;
    if (Tools::exists(m_app) && (fs::remove_all(base::Fs::path(m_app), ec), ec))
    {
        return Tools::fail("cannot replace " + m_app);
    }

    if (!Tools::makeDir(m_contents + "/MacOS") || !Tools::makeDir(m_contents + "/Resources"))
    {
        return Tools::fail("cannot create " + m_app);
    }

    const std::string exe = m_contents + "/MacOS/" + kExe;

    if (!Tools::copy(stub, exe))
    {
        return Tools::fail("cannot copy " + stub);
    }

    Tools::setMode(exe, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec | fs::perms::others_read |
                            fs::perms::others_exec);

    if (const int code = addPackage(pkgPath); code != kOk)
    {
        return code;
    }

    const bool icon = addIcon();
    std::string why;
    const std::string plist = infoPlist(m_script, m_bundleId, kExe, icon, &why);

    if (plist.empty())
    {
        return Tools::fail("cannot write Info.plist: " + why);
    }

    if (!Tools::write(m_contents + "/Info.plist", plist))
    {
        return Tools::fail("cannot write Info.plist");
    }

    Tools::write(m_contents + "/PkgInfo", "APPL????");

    if (const int code = deploy(stub); code != kOk)
    {
        return code;
    }

    // signed last, so the signature covers the libraries and the package
    if (m_p.isSet("sign-cmd") ? !Tools::runSignCmd(m_p.value("sign-cmd"), m_app)
                              : !Tools::run("/usr/bin/codesign", { "--force", "--deep", "--sign", "-", m_app }))
    {
        return Tools::kFail;
    }

    const auto bundled = base::Sha256::file(m_contents + "/Resources/setup.upkg");
    const auto original = base::Sha256::file(pkgPath);
    if (!bundled || bundled != original)
    {
        return Tools::fail("the signing step changed the bundled package; the app must not be used");
    }

    std::cout << "wrote " << m_app << " (" << m_bundleId << ", " << m_script.name << " " << m_script.version << ")\n";
    return kOk;
}

int AppBuild::addPackage(const std::string& pkgPath) const
{
    const std::string res = m_contents + "/Resources/setup.upkg";

    if (!Tools::copy(pkgPath, res))
    {
        return Tools::fail("cannot copy " + pkgPath);
    }

    const std::string sigPath = m_p.isSet("signature") ? m_p.value("signature") : pkgPath + ".sig";

    if (Tools::exists(sigPath))
    {
        return Tools::copy(sigPath, res + ".sig") ? kOk : Tools::fail("cannot copy " + sigPath);
    }

    if (m_p.isSet("signature"))
    {
        return Tools::fail(sigPath + " does not exist");
    }

    std::cerr << "note: " << pkgPath
              << " has no .sig; setup programs with a root certificate built in will refuse it\n";
    return kOk;
}

bool AppBuild::addIcon() const
{
    if (m_script.wizardIcon.empty())
    {
        return false;
    }

    const std::string png = base::Fs::utf8(base::Fs::path(m_script.payloadDir) / base::Fs::path(m_script.wizardIcon));
    std::string ignored;
    const bool icon =
        Tools::isFile(png) &&
        Tools::run("/usr/bin/sips", { "-s", "format", "icns", png, "--out", m_contents + "/Resources/AppIcon.icns" },
                   &ignored);

    if (!icon)
    {
        std::cerr << "note: could not turn " << m_script.wizardIcon
                  << " into an app icon; the app uses the default one\n";
    }

    return icon;
}

int AppBuild::deploy(const std::string& stub) const
{
    if (m_p.isSet("no-deploy"))
    {
        return kOk;
    }

    const std::string tool =
        m_p.isSet("deploy-tool") ? m_p.value("deploy-tool") : base::Process::findExecutable("macdeployqt");

    if (tool.empty())
    {
        return Tools::usage("macdeployqt not found; give --deploy-tool, or --no-deploy for a self-contained stub");
    }

    std::vector<std::string> argv{ m_app, "-no-codesign", "-verbose=1" };

    for (const std::string& d : Tools::rpathsOf(stub))
    {
        argv.push_back("-libpath=" + d);
    }

    std::cout << "deploying Qt into " << Tools::fileName(m_app) << "\n" << std::flush;
    return Tools::run(tool, argv) ? kOk : Tools::kFail;
}
