#include "CtlMain.h"

#include "AgentCommand.h"
#include "CatalogCommand.h"
#include "CertCommand.h"
#include "Cli.h"
#include "ExternalCommand.h"
#include "FindCommand.h"
#include "FleetCommand.h"
#include "InstallerCommand.h"
#include "KeyCommand.h"
#include "NativePackaging.h"
#include "PublishCommands.h"
#include "ScriptCommands.h"
#include "SfxCommand.h"
#include "TokenFile.h"
#include "updraft/base/BuildVersion.h"
#include "updraft/base/CommandLine.h"
#include "updraft/base/Text.h"
#include "updraft/keys/KnownFleet.h"
#ifdef UPDRAFT_MAC_PACKAGING
#include "MacPackaging.h"
#endif

#include <cstdio>
#include <cstdlib>
#include <iostream>

using namespace updraft;

int CtlMain::run(const std::vector<std::string>& args)
{
    if (args.empty() || args[0] == "-h" || args[0] == "--help" || args[0] == "help")
    {
        usage();
        return args.empty() ? Cli::kUsage : Cli::kOk;
    }

    keys::KeyRing::useSystem();
    keys::KnownFleet::useSystem();

    if (args[0] == "version" || args[0] == "--version")
    {
        std::cout << base::BuildVersion::line("updraftctl") << " (UDS format " << uds::Program::kFormat << ")\n";
        return Cli::kOk;
    }

    FindCommand::goWhereFound();
    return runCommand(args);
}

int CtlMain::runCommand(const std::vector<std::string>& args)
{
    const auto command = commands().find(args[0]);

    if (command == commands().end())
    {
        std::cerr << "error: unknown command '" << args[0] << "'\n";
        usage();
        return Cli::kUsage;
    }

    std::string why;
    if (!TokenFile::load(args, &why))
    {
        std::cerr << "error: " << why << "\n";
        return Cli::kUsage;
    }

    return command->second(std::vector<std::string>(args.begin() + 1, args.end()));
}

void CtlMain::usage()
{
    std::cerr
        << "updraftctl <command> [options]\n\n"
           "  compile   SCRIPT [-p PLATFORM] [--payload DIR] [-D NAME=VALUE]... [-o FILE]   compile to IR (.udsc JSON)\n"
           "  grammar   --vscode [-o FILE]   TextMate grammar for tools/vscode-uds (generated from the op table)\n"
           "  lint      SCRIPT [-D NAME=VALUE]...                                            check for all three platforms\n"
           "  package   SCRIPT -o OUT.upkg --payload DIR [-p PLATFORM] [--uninstall SCRIPT] [-D ...] [--level N]\n"
           "  cert      root NAME | request ID | issue ID.csr --may ... | renew | revoke | show FILE    certificates, accounts and the trust file\n"
           "  key       import FILE | show | remove FINGERPRINT | backup FILE | restore FILE | github   your approval key on this computer; then no --key is needed\n"
           "  delta     OLD.upkg NEW.upkg -o X.udelta                                                  binary delta between two packages (attach with release --delta)\n"
           "  external  add FILE|--url URL --platform ID -o SPEC.json                                    describe a vendor installer (Qt, an MSI...) to publish with release --external\n"
           "  release   create (--repo O/R | --to dir:PATH) --key K PKG...                               approve a manifest and publish a release (GitHub, or a folder for any static host)\n"
           "  policy    show|promote|rollout|recall|step-back|unrecall|pin|unpin|override|expire|renew ...       edit + approve channels.json\n"
           "  catalog   show|grant|withdraw|set|remove|category|collection ...                           the software people can choose (catalog.json)\n"
           "  verify    FILE [--root root.pem] [--trust trust.json]                                    check an approved manifest, policy, catalogue or trust file\n"
           "  agent     status|products|check|pause|resume|history [N]|jobs [N]|install P V|rollback P [V]|cancel J\n"
           "            control a running updraftd; --wait follows install/rollback with a progress bar\n"
           "            approve P [V] [--tonight] | skip P [V]: a release waiting for approval (install_mode ask)\n"
           "  fleet     status --server URL [--product P] [--channel C] [--json]              machines per version, failures, rollbacks (updraftfleetd)\n"
           "            machines|compliance --server URL [--json]                     inventory / rule results (compliance --fail-on-noncompliant for CI)\n"
           "            push --server URL --key FILE --action install|rollback|check-now|pause|resume ...   approve a command and send it through the server\n"
           "  approve-package FILE.upkg --key K [-o FILE.sig]                                          approve a package for installers run by hand (with --root and --trust, or after fleet trust)\n"
           "  sfx       FILE.upkg -o INSTALLER [--stub updraft-setup] [--signature FILE.sig]                                 single-file installer (stub + package; default stub: updraft-setup-static, else updraft-setup)\n"
           "  installer FILE|FOLDER -o OUT.exe|.msi|.deb|.rpm|.pkg|.dmg|.sit [--name N] [--id ID] [--version V] [--publisher P] [--system S]   an installer for computers without Updraft\n"
           "  deb       FILE.upkg -o Name.deb --stub updraft-setup [--arch amd64|arm64] [--set N=V]... [--sections a,b] [--agent-config F]   Debian package that runs the setup silently\n"
           "  rpm       FILE.upkg -o Name.rpm --stub updraft-setup [--arch x86_64|aarch64] [--set N=V]... [--sections a,b] [--agent-config F]   RPM package, same layout\n"
#ifdef UPDRAFT_MAC_PACKAGING
           "  macapp    FILE.upkg -o Name.app [--bundle-id ID] [--stub F] [--deploy-tool macdeployqt] [--sign-cmd CMD]   signable macOS setup app (package as a resource)\n"
           "  dmg       Name.app -o Name.dmg [--volname V] [--sign-cmd CMD]                             disk image: the app + an Applications link\n"
           "  pkg       Name.app -o Name.pkg [--identifier ID] [--set N=V]... [--sections a,b] [--sign IDENTITY]   Installer package that runs the app silently\n"
#endif
           "  inspect   FILE.upkg | FILE.udsc                                                show package or IR contents\n"
           "  run       SCRIPT|FILE.upkg [--payload DIR] [--instdir DIR] [--sandbox DIR] [--mode MODE] [--prev VERSION]\n"
           "            [--sections a,b] [--dry-run] [--save-log FILE] [-D ...]            headless run (developer runner)\n"
           "            [--set NAME=VALUE]... [--trace] [--trace-json FILE] [--break-on-fail]   (debugging)\n"
           "  uninstall SCRIPT|FILE.upkg --log FILE [--instdir DIR] [--sandbox DIR]         undo a run using its install log\n\n"
           "PLATFORM is e.g. linux-x64, macos-arm64, windows-x64 (default: this machine). Exit code 0 = success, 1 = failure, 2 = usage.\n";
}

const std::map<std::string, CtlMain::Command, std::less<>>& CtlMain::commands()
{
    static const std::map<std::string, Command, std::less<>> table =
    {
        {
            "compile",
            ScriptCommands::compile
        },
        {
            "lint",
            ScriptCommands::lint
        },
        {
            "package",
            ScriptCommands::package
        },
        {
            "inspect",
            ScriptCommands::inspect
        },
        {
            "run",
            ScriptCommands::run
        },
        {
            "grammar",
            ScriptCommands::grammar
        },
        {
            "uninstall",
            ScriptCommands::uninstall
        },
        {
            "sfx",
            SfxCommand::run
        },
        {
            "installer",
            InstallerCommand::run
        },
        {
            "deb",
            cmdDeb
        },
        {
            "rpm",
            cmdRpm
        },
#ifdef UPDRAFT_MAC_PACKAGING
                {
                    "macapp",
                    MacPackaging::app
                },
        {
            "dmg",
            MacPackaging::dmg
        },
        {
            "pkg",
            MacPackaging::pkg
        },
#endif
                {
                    "agent",
                    AgentCommand::run
                },
        {
            "fleet",
            FleetCommand::run
        },
        {
            "external",
            ExternalCommand::run
        },
        {
            "delta",
            PublishCommands::delta
        },
        {
            "approve-package",
            PublishCommands::approvePackage
        },
        {
            "key",
            [](const std::vector<std::string>& args)
            {
                return KeyCommand::run(args);
            }
        },
        {
            "cert",
            [](const std::vector<std::string>& args)
            {
                return CertCommand::run(args);
            }
        },
        {
            "release",
            PublishCommands::release
        },
        {
            "policy",
            PublishCommands::policy
        },
        {
            "catalog",
            CatalogCommand::run
        },
        {
            "verify",
            PublishCommands::verify
        },
    };

    return table;
}
