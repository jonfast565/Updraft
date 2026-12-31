#include "InstallerBuild.h"

#include "AppBuild.h"
#include "LinuxPackage.h"
#include "Tools.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"

#include <filesystem>
#include <iostream>
#include <unistd.h>

using namespace updraft;
namespace fs = std::filesystem;

int InstallerBuild::run()
{
    if (!readPlist())
    {
        return Tools::kFail;
    }

    if (const int code = checkScript(); code != AppBuild::kOk)
    {
        return code;
    }

    if (const int code = checkSettings(); code != AppBuild::kOk)
    {
        return code;
    }

    const std::string identifier = m_p.isSet("identifier") ? m_p.value("identifier") : m_bundleId + ".pkg";
    const base::ScratchDir work;

    if (!work.isValid())
    {
        return Tools::fail("cannot create a temporary folder");
    }

    if (const int code = buildComponent(work.path(), identifier); code != AppBuild::kOk)
    {
        return code;
    }

    return buildProduct(work.path() + "/component.pkg", identifier);
}

int InstallerBuild::checkSettings() const
{
    for (const std::string& setting : m_p.values("set"))
    {
        if (setting.find('=') == std::string::npos || setting.front() == '=')
        {
            return Tools::usage("--set needs NAME=VALUE (got '" + setting + "')");
        }
    }

    return AppBuild::kOk;
}

int InstallerBuild::buildComponent(const std::string& work, const std::string& identifier) const
{
    const std::string rel = "Library/Application Support/Updraft/Setup/" + Tools::fileName(m_app);
    const std::string root = work + "/root";
    const std::string scripts = work + "/scripts";

    Tools::makeDir(root + "/Library/Application Support/Updraft/Setup");
    Tools::makeDir(scripts);

    if (!Tools::run("/usr/bin/ditto", { m_app, root + "/" + rel }))
    {
        return Tools::kFail;
    }

    std::string enroll;

    if (const int code = stageAgentConfig(root + "/" + rel, &enroll); code != AppBuild::kOk)
    {
        return code;
    }

    if (!Tools::write(scripts + "/postinstall", postinstall(rel, enroll)))
    {
        return Tools::fail("cannot write the postinstall script");
    }

    Tools::setMode(scripts + "/postinstall", fs::perms::owner_all | fs::perms::group_read | fs::perms::group_exec |
                                                 fs::perms::others_read | fs::perms::others_exec);

    const std::string component = work + "/component.pkg";
    if (!Tools::run("/usr/bin/pkgbuild",
    {
        "--root", root, "--identifier", identifier, "--version", m_version, "--scripts", scripts, "--install-location",
        "/", component
    }))
    {
        return Tools::kFail;
    }

    return AppBuild::kOk;
}

int InstallerBuild::buildProduct(const std::string& component, const std::string& identifier) const
{
    const std::string outPkg = Tools::clean(m_p.value("output"));
    std::error_code ec;

    fs::remove(base::Fs::path(outPkg), ec);

    std::vector<std::string> arguments{ "--package", component };

    if (m_p.isSet("sign"))
    {
        arguments.push_back("--sign");
        arguments.push_back(m_p.value("sign"));
    }

    arguments.push_back(outPkg);

    if (!Tools::run("/usr/bin/productbuild", arguments))
    {
        return Tools::kFail;
    }

    std::cout << "wrote " << outPkg << " (" << identifier << " " << m_version << ")\n";
    return AppBuild::kOk;
}

bool InstallerBuild::readPlist()
{
    const auto key = [&](const char* k, std::string* v)
    {
        if (!Tools::run("/usr/bin/plutil", { "-extract", k, "raw", m_plist }, v))
        {
            return false;
        }

        *v = base::Text::trimmed(*v);

        return true;
    };

    return key("CFBundleIdentifier", &m_bundleId) && key("CFBundleShortVersionString", &m_version) &&
           key("CFBundleExecutable", &m_exe);
}

int InstallerBuild::checkScript() const
{
    const base::ScratchDir probe;

    if (!probe.isValid())
    {
        return Tools::fail("cannot create a temporary folder");
    }

    const auto script = Tools::readPackage(m_app + "/Contents/Resources/setup.upkg", probe.path() + "/pkg");

    if (!script)
    {
        return Tools::kFail;
    }

    if (script->admin)
    {
        return AppBuild::kOk;
    }

    return Tools::fail(
        "this script installs for the current user (RequestExecutionLevel user), but an Installer package runs as root, "
        "so it would put root-owned files in whichever home folder it finds. Use `RequestExecutionLevel admin` "
        "(with InstallDir \"$APPDIR/...\" the product lands in /Applications), or ship the .dmg/.app for per-user installs.");
}

int InstallerBuild::stageAgentConfig(const std::string& stagedApp, std::string* enroll) const
{
    if (!m_p.isSet("agent-config"))
    {
        return AppBuild::kOk;
    }

    const std::string path = m_p.value("agent-config");
    const auto data = base::Fs::readFile(path, 16 * 1024 * 1024);
    std::string why;

    if (!data)
    {
        return Tools::fail("cannot read " + path);
    }

    if (!agent::AgentConfig::fromJson(*data, &why))
    {
        return Tools::fail(path + " would be refused by the agent: " + why);
    }

    if (!Tools::copy(path, stagedApp + ".agent.json"))
    {
        return Tools::fail("cannot stage the agent config");
    }

    *enroll = "# enroll this machine: an agent config that is already there is never replaced\n"
              "if [ ! -e \"/Library/Application Support/Updraft/agent.json\" ]; then\n"
              "  cp \"$APP.agent.json\" \"/Library/Application Support/Updraft/agent.json\"\n"
              "  chmod 600 \"/Library/Application Support/Updraft/agent.json\"\n"
              "fi\n";

    return AppBuild::kOk;
}

std::string InstallerBuild::postinstall(const std::string& rel, const std::string& enroll) const
{
    std::vector<std::string> silent =
        nativepkg::LinuxPackage::silentSetupArguments(m_p.values("set"), m_p.value("sections"));
    const std::string first = silent.front(); // "/S"

    silent.erase(silent.begin());

    const std::string cmd = "\"$APP/Contents/MacOS/" + m_exe + "\" " + first + " --log \"/Library/Logs/Updraft/" +
                            m_bundleId + "-setup.log\" " + base::Text::join(silent, " ");

    return "#!/bin/sh\n"
           "# Generated by updraftctl pkg: installs " +
           m_bundleId +
           " silently with the setup app this package copied.\n"
           "set -e\n"
           "APP=\"$2/" +
           rel +
           "\"\n"
           "mkdir -p /Library/Logs/Updraft\n" +
           enroll + cmd + "\n";
}
