#include "LinuxPackageCommand.h"

#include "LinuxPackage.h"
#include "PackageScript.h"
#include "Spec.h"
#include "updraft/agent_config/AgentConfig.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Fs.h"
#include "updraft/base/Json.h"
#include "updraft/base/JsonParseOptions.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Text.h"
#include "updraft/installers/DebWriter.h"
#include "updraft/installers/RpmWriter.h"

#include <algorithm>
#include <filesystem>
#include <iostream>

namespace
{

using namespace updraft;

}

base::CommandLine LinuxPackageCommand::options() const
{
    base::CommandLine line("updraftctl " + m_kind, m_rpm ? "An RPM package around the setup program"
                                                         : "A Debian package around the setup program");

    line.add({ "output", "file", "Output file", "", { "o" } })
        .add({ "stub", "file", "The Linux updraft-setup program for the target architecture (required)", "" })
        .add(
        {
            "arch", "arch",
            m_rpm ? "x86_64 or aarch64 (default: from the package's target)"
                  : "amd64 or arm64 (default: from the package's target)",
            ""
        })
        .add({ "set", "n=v", "Answer for the silent install: NAME=VALUE (repeatable)", "", {}, true })
        .add({ "sections", "ids", "Sections to install (comma list)", "" })
        .add(
        {
            "agent-config", "file",
            "An agent config to put in /etc/updraft/agent.json when there is none (fleet enrollment)", ""
        })
        .add({ "maintainer", "text", "Maintainer line (deb) ", "" })
        .add({ "signature", "file", "Detached package signature (default: PKG.sig when present)", "" })
        .positionals(0, 64, "FILE.upkg");
    return line;
}

int LinuxPackageCommand::run(const std::vector<std::string>& args)
{
    base::CommandLine line = options();
    std::string why;

    if (!line.parse(args, &why))
    {
        return usage("error: " + why + "\n");
    }

    if (line.helpRequested())
    {
        std::cout << line.helpText();
        return kOk;
    }

    if (line.positional().size() != 1 || !line.isSet("output") || !line.isSet("stub"))
    {
        return usage(
            "usage: updraftctl " + m_kind +
            " FILE.upkg -o OUT --stub updraft-setup [--arch A] [--set N=V]... [--sections a,b] [--agent-config F]\n");
    }

    const std::string pkgPath = line.positional()[0];
    const auto facts = scriptFacts(pkgPath);

    if (!facts)
    {
        return kFail;
    }

    nativepkg::Spec spec;

    if (const int code = fill(line, *facts, pkgPath, &spec); code != kOk)
    {
        return code;
    }

    std::error_code ec;
    const std::string outPath =
        base::Fs::utf8(std::filesystem::absolute(base::Fs::path(line.value("output")), ec).lexically_normal());

    const std::string unfinished = outPath + ".part";
    const installers::LinuxContents contents = nativepkg::LinuxPackage::contents(spec);

    why =
        m_rpm ? installers::RpmWriter::write(contents, unfinished) : installers::DebWriter::write(contents, unfinished);

    if (why.empty())
    {
        std::filesystem::rename(base::Fs::path(unfinished), base::Fs::path(outPath), ec);
        why = ec ? "cannot write " + outPath : "";
    }

    std::filesystem::remove(base::Fs::path(unfinished), ec);

    if (!why.empty())
    {
        return fail(why);
    }

    std::cout << "wrote " << outPath << " (" << contents.name << " " << contents.version << ", " << spec.arch << ")\n";
    return kOk;
}

bool LinuxPackageCommand::elfMatches(const std::string& b, const std::string& arch)
{
    if (b.size() < 20 ||
        b.compare(0, 4,
                  "\x7f"
                  "ELF") != 0 ||
        b[5] != 1)
    {
        return false;
    }

    const auto machine = std::uint16_t(static_cast<unsigned char>(b[18]) | static_cast<unsigned char>(b[19]) << 8);

    return (arch == "amd64" || arch == "x86_64") ? machine == 0x3E : machine == 0xB7;
}

std::optional<PackageScript> LinuxPackageCommand::scriptFacts(const std::string& pkgPath) const
{
    const base::ScratchDir work;
    std::string why;

    if (!work.isValid())
    {
        fail("cannot make a scratch folder");
        return std::nullopt;
    }

    auto script = PackageScript::read(pkgPath, work.path() + "/pkg", &why);

    if (!script)
    {
        fail(why);
    }

    return script;
}

int LinuxPackageCommand::fill(const base::CommandLine& p, const PackageScript& f, const std::string& pkgPath,
                              nativepkg::Spec* s) const
{
    if (f.target.rfind("linux-", 0) != 0)
    {
        return fail("the package is for " + f.target + "; a " + m_kind +
                    " needs a linux package (updraftctl package -p linux-x64 …)");
    }

    if (!f.admin)
    {
        return fail(
            "this script installs for the current user (RequestExecutionLevel user), but a " + m_kind +
            " installs as root, so it would put the product in root's home folder. Use `RequestExecutionLevel admin` "
            "(with InstallDir \"$APPDIR/...\" the product lands in /opt).");
    }

    const bool arm = f.target == "linux-arm64";

    s->arch = p.isSet("arch") ? p.value("arch") : m_rpm ? (arm ? "aarch64" : "x86_64") : (arm ? "arm64" : "amd64");

    const std::vector<std::string> ok =
        m_rpm ? std::vector<std::string>{ "x86_64", "aarch64" } : std::vector<std::string>{ "amd64", "arm64" };
    if (std::ranges::find(ok, s->arch) == ok.end())
    {
        return usage("error: --arch must be " + base::Text::join(ok, " or ") + "\n");
    }

    if (arm != (s->arch == "arm64" || s->arch == "aarch64"))
    {
        return usage("error: --arch " + s->arch + " does not match the package's target " + f.target + "\n");
    }

    if (const int code = readInputs(p, pkgPath, s); code != kOk)
    {
        return code;
    }

    for (const std::string& kv : p.values("set"))
    {
        if (kv.find('=') == std::string::npos || kv.front() == '=')
        {
            return usage("error: --set needs NAME=VALUE (got '" + kv + "')\n");
        }
    }

    s->sets = p.values("set");
    s->sections = p.value("sections");
    s->product = f.product;
    s->name = f.name.empty() ? f.product : f.name;
    s->version = f.version;
    s->description = s->name;
    s->maintainer = p.isSet("maintainer") ? p.value("maintainer") : "Unknown <root@localhost>";

    // where the setup (running as root) will install: needed to remove it again
    std::string why;

    s->instDir = f.linuxRootInstallDir(&why);

    if (s->instDir.empty())
    {
        std::cerr << "warning: cannot work out the install folder (" << why
                  << "); removing the package will not uninstall the product\n";
    }

    return kOk;
}

int LinuxPackageCommand::readInputs(const base::CommandLine& p, const std::string& pkgPath, nativepkg::Spec* s)
{
    const auto read = [](const std::string& path, std::string* d)
    {
        auto content = base::Fs::readFile(path, kMaxInput);

        if (!content)
        {
            return false;
        }

        *d = std::move(*content);

        return true;
    };

    if (!read(p.value("stub"), &s->stub))
    {
        return fail("cannot read " + p.value("stub"));
    }

    if (!elfMatches(s->stub, s->arch))
    {
        return fail(p.value("stub") + " is not a little-endian Linux (ELF) program for " + s->arch);
    }

    if (!read(pkgPath, &s->upkg))
    {
        return fail("cannot read " + pkgPath);
    }

    const std::string sigPath = p.isSet("signature") ? p.value("signature") : pkgPath + ".sig";
    std::error_code ec;
    if (std::filesystem::exists(base::Fs::path(sigPath), ec) && !read(sigPath, &s->signature))
    {
        return fail("cannot read " + sigPath);
    }

    if (!p.isSet("agent-config"))
    {
        return kOk;
    }

    if (!read(p.value("agent-config"), &s->agentConfig))
    {
        return fail("cannot read " + p.value("agent-config"));
    }

    std::string why;
    if (!agent::AgentConfig::fromJson(s->agentConfig, &why))
    {
        return fail(p.value("agent-config") + " would be refused by the agent: " + why);
    }

    return kOk;
}
