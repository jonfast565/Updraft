#include "MacPackaging.h"
#include "NativePackaging.h"
#include "PackageScript.h"

#include "updraft/agent/AgentConfig.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/Plist.h"
#include "updraft/base/Process.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
using base::CommandLine;
using base::Fs;
using base::Plist;
using base::Process;
using base::Text;
namespace fs = std::filesystem;

namespace
{

constexpr int kOk = 0, kFail = 1, kUsage = 2;

int fail(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kFail;
}

int usage(const std::string& why)
{
    std::cerr << "error: " << why << "\n";
    return kUsage;
}

// Small path and process helpers shared by the three commands.
class Tools
{
public:
    // Absolute, with "." and ".." resolved and no trailing slash (shell completion adds one to Acme.app/).
    static std::string clean(const std::string& path)
    {
        std::error_code ec;
        std::string s = Fs::utf8(fs::absolute(Fs::path(path), ec).lexically_normal());

        while (s.size() > 1 && s.back() == '/')
        {
            s.pop_back();
        }

        return s;
    }

    static std::string fileName(const std::string& path) { return Fs::utf8(Fs::path(path).filename()); }

    static bool isFile(const std::string& path)
    {
        std::error_code ec;
        return fs::is_regular_file(Fs::path(path), ec);
    }

    static bool isDir(const std::string& path)
    {
        std::error_code ec;
        return fs::is_directory(Fs::path(path), ec);
    }

    static bool exists(const std::string& path)
    {
        std::error_code ec;
        return fs::exists(Fs::path(path), ec);
    }

    static bool isExecutable(const std::string& path) { return isFile(path) && ::access(path.c_str(), X_OK) == 0; }

    static bool makeDir(const std::string& path) { return Fs::makeDirs(path); }

    static bool copy(const std::string& from, const std::string& to)
    {
        std::error_code ec;
        return fs::copy_file(Fs::path(from), Fs::path(to), fs::copy_options::none, ec) && !ec;
    }

    static bool setMode(const std::string& path, fs::perms mode)
    {
        std::error_code ec;
        fs::permissions(Fs::path(path), mode, fs::perm_options::replace, ec);
        return !ec;
    }

    static bool write(const std::string& path, std::string_view data)
    {
        return Fs::writeFileAtomic(path, data, Fs::Access::KeepOrShared);
    }

    // Runs a tool; on failure says which and shows what it printed.
    static bool run(const std::string& program, const std::vector<std::string>& argv, std::string* output = nullptr)
    {
        const Process::Outcome r = Process::run(program, argv);

        if (!r.started)
        {
            return fail(r.error), false;
        }

        if (r.timedOut)
        {
            return fail(program + " did not finish"), false;
        }

        if (output)
        {
            *output = r.output;
        }

        if (r.ok())
        {
            return true;
        }

        std::cerr << "error: " << fileName(program) << " failed ("
                  << (r.crashed ? std::string("crashed") : "exit " + std::to_string(r.exitCode)) << "):\n"
                  << r.output << "\n";
        return false;
    }

    // --sign-cmd "codesign --force --options runtime --timestamp -s \"Developer ID Application: …\" {file}"
    static bool runSignCmd(const std::string& cmd, const std::string& file)
    {
        std::vector<std::string> argv = Process::splitCommand(cmd);
        bool usesFile = false;

        for (std::string& a : argv)
        {
            if (Text::contains(a, "{file}"))
            {
                a = Text::replaceAll(a, "{file}", file);
                usesFile = true;
            }
        }

        if (argv.empty() || !usesFile)
        {
            return fail("--sign-cmd must name the file with {file}"), false;
        }

        const std::string program = argv.front();
        argv.erase(argv.begin());
        return run(program, argv);
    }

    // Parses, checks the positional count and -o; false when the command should stop with kUsage.
    static bool parse(CommandLine& p, const std::vector<std::string>& args)
    {
        p.positionals(0, 64, "INPUT");

        std::string why;
        if (!p.parse(args, &why))
        {
            return usage(why), false;
        }

        if (p.positional().size() != 1)
        {
            return usage("expected 1 argument(s)"), false;
        }

        if (!p.isSet("output"))
        {
            return usage("-o is required"), false;
        }

        return true;
    }

    static std::optional<PackageScript> readPackage(const std::string& pkgPath, const std::string& workDir)
    {
        std::string why;
        auto s = PackageScript::read(pkgPath, workDir, &why);

        if (!s)
        {
            fail(why);
        }

        return s;
    }
};

// The wizard executable next to updraftctl (installed layout) or in the build tree's sibling folder.
std::string defaultStub()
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

// Folders the stub finds its own (non-Qt) libraries in: its LC_RPATH entries, so macdeployqt can copy them.
std::vector<std::string> rpathsOf(const std::string& binary)
{
    std::string text;

    if (!Tools::run("/usr/bin/otool", { "-l", binary }, &text))
    {
        return {};
    }

    std::vector<std::string> dirs;

    for (const std::string& raw : Text::split(text, '\n'))
    {
        const std::string line = Text::trimmed(raw); // "path /x/y (offset 12)"
        const std::size_t at = line.rfind(" (offset ");

        if (line.rfind("path ", 0) != 0 || at == std::string::npos || at <= 5 || line.back() != ')')
        {
            continue;
        }

        const std::string digits = line.substr(at + 9, line.size() - at - 10);
        if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
        {
            continue;
        }

        const std::string d = line.substr(5, at - 5);
        if (d.front() != '@' && Tools::isDir(d))
        {
            dirs.push_back(d);
        }
    }

    return dirs;
}

// Empty with *error when a name or version cannot go in XML.
std::string infoPlist(const PackageScript& p, const std::string& bundleId, const std::string& exe, bool icon,
                      std::string* error)
{
    const std::string version = p.version.empty() ? "1.0" : p.version;
    const std::string name = (p.name.empty() ? p.product : p.name) + " Setup";
    Plist::Dict d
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
            Plist::boolean(true)
        },
        {
            "NSPrincipalClass",
            "NSApplication"
        }
    };

    if (icon)
    {
        d.emplace_back("CFBundleIconFile", "AppIcon");
    }

    return Plist(std::move(d)).toXml(error);
}

// Reverse DNS: at least two dot-separated labels of letters, digits and '-'.
bool isBundleId(const std::string& id)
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

// One app bundle being assembled: the stub, the package (+ signature), the icon, Info.plist, libraries, signature.
class AppBuild
{
public:
    AppBuild(const CommandLine& p, const PackageScript& script, std::string app, std::string bundleId)
        : m_p(p),
          m_script(script),
          m_app(std::move(app)),
          m_contents(m_app + "/Contents"),
          m_bundleId(std::move(bundleId))
    {}

    int run(const std::string& pkgPath, const std::string& stub)
    {
        std::error_code ec;
        if (Tools::exists(m_app) && (fs::remove_all(Fs::path(m_app), ec), ec))
        {
            return fail("cannot replace " + m_app);
        }

        if (!Tools::makeDir(m_contents + "/MacOS") || !Tools::makeDir(m_contents + "/Resources"))
        {
            return fail("cannot create " + m_app);
        }

        const std::string exe = m_contents + "/MacOS/" + kExe;

        if (!Tools::copy(stub, exe))
        {
            return fail("cannot copy " + stub);
        }

        Tools::setMode(exe, fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                fs::perms::others_read | fs::perms::others_exec);

        if (const int code = addPackage(pkgPath); code != kOk)
        {
            return code;
        }

        const bool icon = addIcon();
        std::string why;
        const std::string plist = infoPlist(m_script, m_bundleId, kExe, icon, &why);

        if (plist.empty())
        {
            return fail("cannot write Info.plist: " + why);
        }

        if (!Tools::write(m_contents + "/Info.plist", plist))
        {
            return fail("cannot write Info.plist");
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
            return kFail;
        }

        const auto bundled = base::Sha256::file(m_contents + "/Resources/setup.upkg"),
                   original = base::Sha256::file(pkgPath);
        if (!bundled || bundled != original)
        {
            return fail("the signing step changed the bundled package; the app must not be used");
        }

        std::cout << "wrote " << m_app << " (" << m_bundleId << ", " << m_script.name << " " << m_script.version
                  << ")\n";
        return kOk;
    }

private:
    static constexpr const char* kExe = "Setup";

    // the package and its signature are resources: inside the bundle's seal, so a changed package breaks the signature
    int addPackage(const std::string& pkgPath) const
    {
        const std::string res = m_contents + "/Resources/setup.upkg";

        if (!Tools::copy(pkgPath, res))
        {
            return fail("cannot copy " + pkgPath);
        }

        const std::string sigPath = m_p.isSet("signature") ? m_p.value("signature") : pkgPath + ".sig";

        if (Tools::exists(sigPath))
        {
            return Tools::copy(sigPath, res + ".sig") ? kOk : fail("cannot copy " + sigPath);
        }

        if (m_p.isSet("signature"))
        {
            return fail(sigPath + " does not exist");
        }

        std::cerr << "note: " << pkgPath
                  << " has no .sig; setup programs with a root certificate built in will refuse it\n";
        return kOk;
    }

    // the publisher's WizardIcon as the app icon
    bool addIcon() const
    {
        if (m_script.wizardIcon.empty())
        {
            return false;
        }

        const std::string png = Fs::utf8(Fs::path(m_script.payloadDir) / Fs::path(m_script.wizardIcon));
        std::string ignored;
        const bool icon =
            Tools::isFile(png) &&
            Tools::run("/usr/bin/sips",
                       { "-s", "format", "icns", png, "--out", m_contents + "/Resources/AppIcon.icns" }, &ignored);

        if (!icon)
        {
            std::cerr << "note: could not turn " << m_script.wizardIcon
                      << " into an app icon; the app uses the default one\n";
        }

        return icon;
    }

    // Qt and the Updraft libraries, so the app runs on a computer without them
    int deploy(const std::string& stub) const
    {
        if (m_p.isSet("no-deploy"))
        {
            return kOk;
        }

        const std::string tool =
            m_p.isSet("deploy-tool") ? m_p.value("deploy-tool") : Process::findExecutable("macdeployqt");

        if (tool.empty())
        {
            return usage("macdeployqt not found; give --deploy-tool, or --no-deploy for a self-contained stub");
        }

        std::vector<std::string> argv{ m_app, "-no-codesign", "-verbose=1" };

        for (const std::string& d : rpathsOf(stub))
        {
            argv.push_back("-libpath=" + d);
        }

        std::cout << "deploying Qt into " << Tools::fileName(m_app) << "\n" << std::flush;
        return Tools::run(tool, argv) ? kOk : kFail;
    }

    const CommandLine& m_p;
    const PackageScript& m_script;
    std::string m_app, m_contents, m_bundleId;
};

// The postinstall script and its staging for pkgbuild.
class InstallerBuild
{
public:
    InstallerBuild(const CommandLine& p, std::string app)
        : m_p(p),
          m_app(std::move(app)),
          m_plist(m_app + "/Contents/Info.plist")
    {}

    int run()
    {
        if (!readPlist())
        {
            return kFail;
        }

        if (const int code = checkScript(); code != kOk)
        {
            return code;
        }

        const std::string identifier = m_p.isSet("identifier") ? m_p.value("identifier") : m_bundleId + ".pkg";

        for (const std::string& s : m_p.values("set"))
        {
            if (s.find('=') == std::string::npos || s.front() == '=')
            {
                return usage("--set needs NAME=VALUE (got '" + s + "')");
            }
        }

        const base::ScratchDir work;

        if (!work.isValid())
        {
            return fail("cannot create a temporary folder");
        }

        const std::string rel = "Library/Application Support/Updraft/Setup/" + Tools::fileName(m_app);
        const std::string root = work.path() + "/root", scripts = work.path() + "/scripts";
        Tools::makeDir(root + "/Library/Application Support/Updraft/Setup");
        Tools::makeDir(scripts);

        if (!Tools::run("/usr/bin/ditto", { m_app, root + "/" + rel }))
        {
            return kFail;
        }

        std::string enrol;

        if (const int code = stageAgentConfig(root + "/" + rel, &enrol); code != kOk)
        {
            return code;
        }

        if (!Tools::write(scripts + "/postinstall", postinstall(rel, enrol)))
        {
            return fail("cannot write the postinstall script");
        }

        Tools::setMode(scripts + "/postinstall", fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                                     fs::perms::others_read | fs::perms::others_exec);
        const std::string component = work.path() + "/component.pkg";

        if (!Tools::run("/usr/bin/pkgbuild",
        {
            "--root", root, "--identifier", identifier, "--version", m_version, "--scripts", scripts,
            "--install-location", "/", component
        }))
        {
            return kFail;
        }

        const std::string outPkg = Tools::clean(m_p.value("output"));
        std::error_code ec;
        fs::remove(Fs::path(outPkg), ec);
        std::vector<std::string> pb{ "--package", component };

        if (m_p.isSet("sign"))
        {
            pb.push_back("--sign");
            pb.push_back(m_p.value("sign"));
        }

        pb.push_back(outPkg);

        if (!Tools::run("/usr/bin/productbuild", pb))
        {
            return kFail;
        }

        std::cout << "wrote " << outPkg << " (" << identifier << " " << m_version << ")\n";
        return kOk;
    }

private:
    bool readPlist()
    {
        const auto key = [&](const char* k, std::string* v)
        {
            if (!Tools::run("/usr/bin/plutil", { "-extract", k, "raw", m_plist }, v))
            {
                return false;
            }

            *v = Text::trimmed(*v);
            return true;
        };

        return key("CFBundleIdentifier", &m_bundleId) && key("CFBundleShortVersionString", &m_version) &&
               key("CFBundleExecutable", &m_exe);
    }

    // The postinstall runs as root. A per-user script would resolve $HOME, $LOCALAPPDATA… to the wrong account and leave
    // root-owned files in a home folder (seen in a real test install), so only computer-wide scripts are accepted.
    int checkScript() const
    {
        const base::ScratchDir probe;

        if (!probe.isValid())
        {
            return fail("cannot create a temporary folder");
        }

        const auto script = Tools::readPackage(m_app + "/Contents/Resources/setup.upkg", probe.path() + "/pkg");

        if (!script)
        {
            return kFail;
        }

        if (script->admin)
        {
            return kOk;
        }

        return fail(
            "this script installs for the current user (RequestExecutionLevel user), but an Installer package runs as root, "
            "so it would put root-owned files in whichever home folder it finds. Use `RequestExecutionLevel admin` "
            "(with InstallDir \"$APPDIR/...\" the product lands in /Applications), or ship the .dmg/.app for per-user installs.");
    }

    int stageAgentConfig(const std::string& stagedApp, std::string* enrol) const
    {
        if (!m_p.isSet("agent-config"))
        {
            return kOk;
        }

        const std::string path = m_p.value("agent-config");
        const auto data = Fs::readFile(path, 16 * 1024 * 1024);
        std::string why;

        if (!data)
        {
            return fail("cannot read " + path);
        }

        if (!agent::AgentConfig::fromJson(*data, &why))
        {
            return fail(path + " would be refused by the agent: " + why);
        }

        if (!Tools::copy(path, stagedApp + ".agent.json"))
        {
            return fail("cannot stage the agent config");
        }

        *enrol = "# enrol this machine: an agent config that is already there is never replaced\n"
                 "if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]; then\n"
                 "  cp \"$APP.agent.json\" \"/Library/Application Support/Updraft/agent.json\"\n"
                 "  chmod 600 \"/Library/Application Support/Updraft/agent.json\"\n"
                 "fi\n";
        return kOk;
    }

    // postinstall runs as root after the app is copied: the setup app installs for the computer, silently, with the
    // same silent command line the deb and rpm use
    std::string postinstall(const std::string& rel, const std::string& enrol) const
    {
        std::vector<std::string> silent =
            nativepkg::LinuxPackage::silentSetupArguments(m_p.values("set"), m_p.value("sections"));
        const std::string first = silent.front(); // "/S"
        silent.erase(silent.begin());
        const std::string cmd = "\"$APP/Contents/MacOS/" + m_exe + "\" " + first + " --log \"/Library/Logs/Updraft/" +
                                m_bundleId + "-setup.log\" " + Text::join(silent, " ");
        return "#!/bin/sh\n"
               "# Generated by updraftctl pkg: installs " +
               m_bundleId +
               " silently with the setup app this package copied.\n"
               "set -e\n"
               "APP=\"$2/" +
               rel +
               "\"\n"
               "mkdir -p /Library/Logs/Updraft\n" +
               enrol + cmd + "\n";
    }

    const CommandLine& m_p;
    std::string m_app, m_plist, m_bundleId, m_version, m_exe;
};

bool isAppBundle(const std::string& app)
{
    return app.size() > 4 && app.compare(app.size() - 4, 4, ".app") == 0 && Tools::isFile(app + "/Contents/Info.plist");
}

} // namespace

int MacPackaging::app(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl macapp", "A signable app bundle around the setup wizard");
    p.add({ "output", "dir", "Output app bundle (Name.app)", "", { "o" } })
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

    if (!Tools::parse(p, args))
    {
        return kUsage;
    }

    const std::string pkgPath = p.positional()[0];
    const std::string app = Tools::clean(p.value("output"));

    if (app.size() < 4 || app.compare(app.size() - 4, 4, ".app") != 0)
    {
        return usage("-o must end in .app");
    }

    const std::string stub = p.isSet("stub") ? p.value("stub") : defaultStub();

    if (stub.empty() || !Tools::isExecutable(stub))
    {
        return usage("no setup executable found; give --stub");
    }

    const base::ScratchDir work;

    if (!work.isValid())
    {
        return fail("cannot create a temporary folder");
    }

    const auto script = Tools::readPackage(pkgPath, work.path() + "/pkg");

    if (!script)
    {
        return kFail;
    }

    const std::string bundleId = p.isSet("bundle-id") ? p.value("bundle-id") : script->macBundleId;

    if (bundleId.empty())
    {
        return usage("no bundle identifier: add MacBundleId \"com.example.app\" to the script or give --bundle-id");
    }

    if (!isBundleId(bundleId))
    {
        return usage("'" + bundleId + "' is not a reverse-DNS bundle identifier");
    }

    return AppBuild(p, *script, app, bundleId).run(pkgPath, stub);
}

int MacPackaging::dmg(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl dmg", "A compressed disk image with the app and an Applications link");
    p.add({ "output", "file", "Output disk image", "", { "o" } })
        .add({ "volname", "name", "volume name (default: the app's name)", "" })
        .add({ "sign-cmd", "cmd", "command that signs the image; {file} is its path", "" });

    if (!Tools::parse(p, args))
    {
        return kUsage;
    }

    const std::string app = Tools::clean(p.positional()[0]);

    if (!isAppBundle(app))
    {
        return usage(app + " is not an app bundle (make one with updraftctl macapp)");
    }

    const std::string dmg = Tools::clean(p.value("output"));
    const std::string vol = p.isSet("volname") ? p.value("volname") : Fs::utf8(Fs::path(app).stem());
    const base::ScratchDir work;

    if (!work.isValid())
    {
        return fail("cannot create a temporary folder");
    }

    const std::string stage = work.path() + "/stage";
    Tools::makeDir(stage);

    // ditto keeps the signature, symlinks and extended attributes intact
    if (!Tools::run("/usr/bin/ditto", { app, stage + "/" + Tools::fileName(app) }))
    {
        return kFail;
    }

    std::error_code ec;
    fs::create_symlink("/Applications", Fs::path(stage + "/Applications"), ec);

    if (ec)
    {
        return fail("cannot create the Applications link");
    }

    fs::remove(Fs::path(dmg), ec);

    if (!Tools::run("/usr/bin/hdiutil",
                    { "create", "-volname", vol, "-srcfolder", stage, "-fs", "HFS+", "-format", "UDZO", "-ov", dmg }))
    {
        return kFail;
    }

    if (p.isSet("sign-cmd") && !Tools::runSignCmd(p.value("sign-cmd"), dmg))
    {
        return kFail;
    }

    std::cout << "wrote " << dmg << " (" << fs::file_size(Fs::path(dmg), ec) << " bytes)\n";
    return kOk;
}

int MacPackaging::pkg(const std::vector<std::string>& args)
{
    CommandLine p("updraftctl pkg", "An Installer package that runs the app silently after copying it");
    p.add({ "output", "file", "Output installer package", "", { "o" } })
        .add({ "identifier", "id", "package identifier (default: the app's bundle id + .pkg)", "" })
        .add({ "set", "assignment", "answer for the silent install, NAME=VALUE (repeatable)", "", {}, true })
        .add({ "sections", "list", "sections to install (comma-separated)", "" })
        .add(
            {
                "agent-config", "file",
                "agent config to place in /Library/Application Support/Updraft/agent.json when there is none (fleet enrolment)",
                ""
            })
        .add({ "sign", "identity", "Developer ID Installer identity for productbuild --sign", "" });

    if (!Tools::parse(p, args))
    {
        return kUsage;
    }

    const std::string app = Tools::clean(p.positional()[0]);

    if (!isAppBundle(app))
    {
        return usage(app + " is not an app bundle (make one with updraftctl macapp)");
    }

    return InstallerBuild(p, app).run();
}
