#include "updraft/agent_run/ExternalInstaller.h"

#include "Authenticode.h"
#include "OutputLines.h"
#include "TypeRule.h"
#include "updraft/agent_run/AppImage.h"
#include "updraft/agent_run/ExternalResult.h"
#include "updraft/base/Crypto.h"
#include "updraft/base/Fs.h"
#include "updraft/base/ScratchDir.h"
#include "updraft/base/Sha256.h"
#include "updraft/base/Text.h"
#include "updraft/mac_apps/CodeSign.h"

#include <algorithm>
#include <filesystem>
#include <fstream>

namespace updraft::agent
{

using base::Fs;
using base::Text;
namespace fs = std::filesystem;

namespace
{

const std::vector<TypeRule>& rules()
{
    static const std::vector<TypeRule> table =
    {
        {
            InstallerSpec::Type::Msi,
            "windows",
            "msiexec",
            { "/i", "{file}", "/qn", "/norestart" }
        },
        {
            InstallerSpec::Type::Nsis,
            "",
            "",
            { "/S" }
        },
        {
            InstallerSpec::Type::Inno,
            "windows",
            "",
            { "/VERYSILENT", "/SUPPRESSMSGBOXES", "/NORESTART", "/SP-" }
        },
        {
            InstallerSpec::Type::Pkg,
            "macos",
            "/usr/sbin/installer",
            { "-pkg", "{file}", "-target", "/" }
        },
        // Qt Installer Framework: licences accepted ahead of time, every question answered with its default, no prompt
        // to continue.
        {
            InstallerSpec::Type::Qtifw,
            "",
            "",
            { "--accept-licenses", "--accept-obligations", "--default-answer", "--confirm-command", "install" }
        },
        {
            InstallerSpec::Type::Custom,
            "",
            "",
            {}
        },
    };

    return table;
}

}

bool ExternalInstaller::has(const std::vector<int>& codes, int c)
{
    return std::ranges::find(codes, c) != codes.end();
}

std::string ExternalInstaller::sha256Of(const std::string& path, std::int64_t* size)
{
    std::ifstream f(Fs::path(path), std::ios::binary);

    if (!f)
    {
        return {};
    }

    base::Sha256 hash;
    std::vector<char> buf(1 << 16);
    std::int64_t total = 0;

    while (f)
    {
        f.read(buf.data(), std::streamsize(buf.size()));

        const std::streamsize n = f.gcount();

        if (n <= 0)
        {
            break;
        }

        hash.add(std::string_view(buf.data(), std::size_t(n)));
        total += n;
    }

    if (f.bad())
    {
        return {};
    }

    *size = total;

    return base::Crypto::toHex(hash.finish());
}

std::string ExternalInstaller::lastLines(const std::string& output, std::size_t maxUnits)
{
    std::string trimmed = Text::trimmedUnicode(Text::sanitizeUtf8(output));

    if (Text::utf16Length(trimmed) > maxUnits)
    {
        trimmed = "…" + Text::rightUtf16(trimmed, maxUnits);
    }

    return trimmed;
}

std::string ExternalInstaller::joined(const std::vector<std::string>& v)
{
    return Text::join(v, " ");
}

bool ExternalInstaller::matchesManifest(const std::string& file, const std::string& sha256, std::int64_t size)
{
    std::int64_t actualSize = 0;
    const std::string actual = sha256Of(file, &actualSize);

    return actual == Text::lower(sha256) && actualSize == size;
}

// The agent's private copy of the installer.
void ExternalInstaller::makeExecutable(const std::string& file)
{
#ifndef _WIN32
    std::error_code ec;

    fs::permissions(Fs::path(file), fs::perms::owner_exec, fs::perm_options::add, ec);
#else
    (void)file;
#endif
}

// pkgutil and codesign print the signer as "Developer ID ...: Name (TEAMID)" or "TeamIdentifier=TEAMID".
bool ExternalInstaller::verifySigner(const InstallerSpec::Signer& signer, const std::string& file,
                                     const std::string& os, std::string* why)
{
    if (os == "windows")
    {
        *why = signer.subject.empty()
                   ? "only a certificate's subject can be checked on Windows; the manifest names just a Team ID"
                   : Authenticode::check(file, signer.subject);

        return why->empty();
    }

    if (os != "macos")
    {
        *why =
            "the manifest names a vendor signer, which this agent can only check on macOS and Windows; refusing to run it unchecked";

        return false;
    }

    if (signer.teamId.empty())
    {
        *why = "only a Team ID can be checked on macOS; the manifest names just a subject";

        return false;
    }

    const std::string bad = mac_apps::CodeSign::byTeam(file, signer.teamId);
    if (!bad.empty())
    {
        *why = "the installer cannot be trusted: " + bad;

        return false;
    }

    return true;
}

std::string ExternalInstaller::named(const std::string& file, const std::string& folder, const InstallerSpec& spec)
{
    if (spec.type != InstallerSpec::Type::Pkg || folder.empty())
    {
        return file;
    }

    const std::string link = folder + "/installer.pkg";
    std::error_code ec;

    fs::create_symlink(Fs::path(Fs::absolutePath(file)), Fs::path(link), ec);
    return ec ? file : link;
}

// msiexec opens no path with forward slashes: error 1619.
std::string ExternalInstaller::asWritten(const std::string& file, const std::string& os)
{
    return os == "windows" ? Text::replaceAll(file, "/", "\\") : file;
}

// {file} first, then {root} over the result.
std::string ExternalInstaller::expand(const std::string& arg, const std::string& file, const std::string& root)
{
    return Text::replaceAll(Text::replaceAll(arg, "{file}", file), "{root}", root);
}

std::optional<ExternalInstaller::Command> ExternalInstaller::command(const InstallerSpec& spec, const std::string& file,
                                                                     const std::string& os, std::string* why)
{
    for (const TypeRule& r : rules())
    {
        if (r.type != spec.type)
        {
            continue;
        }

        const std::string only = r.onlyOn;
        if (!only.empty() && only != os)
        {
            *why = InstallerSpec::typeName(spec.type) + " installers run on " + only + " only";

            return std::nullopt;
        }

        std::vector<std::string> args = spec.args.empty() ? r.args : spec.args;

        if (spec.args.empty() && spec.type == InstallerSpec::Type::Qtifw && !spec.root.empty())
        {
            args.push_back("--root");
            args.push_back("{root}");
        }

        if (Text::contains(joined(args), "{root}") && spec.root.empty())
        {
            *why = "the arguments use {root} but the manifest names no root";

            return std::nullopt;
        }

        Command command;
        command.program = r.program[0] ? std::string(r.program) : file;

        for (const std::string& a : args)
        {
            command.args.push_back(expand(a, asWritten(file, os), spec.root));
        }

        return command;
    }

    *why = spec.type == InstallerSpec::Type::Dmg ? "dmg installers run on macos only" : "unknown installer type";

    return std::nullopt;
}

// Enough to run an installer, nothing that steers it: no inherited LD_PRELOAD, DYLD_*, PATH entries or proxy
// credentials.
base::Environment ExternalInstaller::cleanEnvironment(const std::string& os)
{
    return base::Environment::scrubbed(os);
}

ExternalResult ExternalInstaller::launch(const InstallerSpec& spec, const std::string& file, const std::string& sha256,
                                         std::int64_t size, const std::string& os)
{
    ExternalResult res;

    if (!matchesManifest(file, sha256, size))
    {
        res.error = "the downloaded installer no longer matches the approved manifest; not running it";
        return res;
    }

    std::string why;

    if (spec.signer && !verifySigner(*spec.signer, file, os, &why))
    {
        res.error = why;
        return res;
    }

    makeExecutable(file);

    std::vector<std::string> args;

    for (const std::string& a : spec.args)
    {
        args.push_back(expand(a, file, spec.root));
    }

    base::Environment env = cleanEnvironment(os);

    const base::Environment sys = base::Environment::system();
    for (const char* k : { "DISPLAY", "WAYLAND_DISPLAY", "XAUTHORITY", "XDG_RUNTIME_DIR", "DBUS_SESSION_BUS_ADDRESS" })
    {
        if (sys.contains(k))
        {
            env.insert(k, sys.value(k));
        }
    }

    const std::string dir = Fs::utf8(Fs::path(Fs::absolutePath(file)).parent_path());
    if (!base::Process::startDetached(file, args, dir, env, &why))
    {
        res.error = "cannot start the installer: " + why;
        return res;
    }

    res.ok = true;
    return res;
}

ExternalResult ExternalInstaller::run(const InstallerSpec& spec, const std::string& file, const std::string& sha256,
                                      std::int64_t size, const std::string& os, const Host& host)
{
    ExternalResult res;

    if (!matchesManifest(file, sha256, size))
    {
        res.error = "the downloaded installer no longer matches the approved manifest; not running it";
        return res;
    }

    if (spec.type == InstallerSpec::Type::Dmg && os == "macos")
    {
        return AppImage(spec, file, host).install();
    }

    std::string why;

    if (spec.signer && !verifySigner(*spec.signer, file, os, &why))
    {
        res.error = why;
        return res;
    }

    const base::ScratchDir names;
    const auto cmd = command(spec, named(file, names.path(), spec), os, &why);

    if (!cmd)
    {
        res.error = why;
        return res;
    }

    makeExecutable(file);
    return execute(*cmd, spec, os, host);
}

ExternalResult ExternalInstaller::execute(const Command& cmd, const InstallerSpec& spec, const std::string& os,
                                          const Host& host)
{
    ExternalResult res;
    const base::ScratchDir work; // the installer's working directory: not the cache, not the install location
    OutputLines lines(host);
    base::Process::Options options;
    options.timeoutMs = int(std::min<std::int64_t>(std::int64_t(spec.timeoutMinutes) * 60 * 1000, INT32_MAX));
    options.environment = cleanEnvironment(os);
    options.workingDir = work.path();

    options.onOutput = [&lines](std::string_view b)
    {
        lines.add(b);
    };

    options.cancelled = [&host]
    {
        return host.cancel && host.cancel->load();
    };

    const auto result = base::Process::run(cmd.program, cmd.args, options);

    if (!result.started)
    {
        res.error = "cannot start the installer: " + result.error;
        return res;
    }

    if (result.cancelled)
    {
        res.error = "cancelled; the installer was stopped part-way and may have left a partial install";
        return res;
    }

    if (result.timedOut)
    {
        res.error =
            "the installer did not finish in " + std::to_string(spec.timeoutMinutes) + " minutes and was stopped";
        return res;
    }

    if (result.crashed)
    {
        res.error = "the installer crashed";
        return res;
    }

    res.exitCode = result.exitCode;

    if (has(spec.successCodes, res.exitCode))
    {
        res.ok = true;
        return res;
    }

    if (has(spec.rebootCodes, res.exitCode))
    {
        res.ok = true;
        res.rebootRequired = true;
        return res;
    }

    const std::string out = lastLines(lines.tail(), 400);

    res.error =
        "the installer exited with code " + std::to_string(res.exitCode) + (out.empty() ? std::string() : ": " + out);
    return res;
}

bool ExternalInstaller::uninstallUsesFile(const InstallerSpec& spec)
{
    if (!spec.uninstall)
    {
        return false;
    }

    return Text::contains(spec.uninstall->program, "{file}") ||
           Text::contains(joined(spec.uninstall->args), "{file}") ||
           (spec.type == InstallerSpec::Type::Msi && spec.uninstall->args.empty());
}

std::optional<ExternalInstaller::Command> ExternalInstaller::uninstallCommand(const InstallerSpec& spec,
                                                                              const std::string& file,
                                                                              const std::string& os, std::string* why)
{
    if (!spec.uninstall)
    {
        *why = "the manifest gives no way to uninstall this installer";

        return std::nullopt;
    }

    Command command;

    if (spec.type == InstallerSpec::Type::Msi)
    {
        if (os != "windows")
        {
            *why = "msi installers run on windows only";

            return std::nullopt;
        }

        command.program = "msiexec";
        command.args = spec.uninstall->args.empty() ? std::vector<std::string>{ "/x", "{file}", "/qn", "/norestart" }
                                                    : spec.uninstall->args;
    }
    else
    {
        command.program = spec.uninstall->program;
        command.args = spec.uninstall->args;
    }

    command.program = expand(command.program, file, spec.root);

    for (std::string& a : command.args)
    {
        a = expand(a, asWritten(file, os), spec.root);
    }

    const bool usesRoot =
        Text::contains(spec.uninstall->program, "{root}") || Text::contains(joined(spec.uninstall->args), "{root}");
    if (usesRoot && spec.root.empty())
    {
        *why = "the uninstall uses {root} but the manifest names no root";

        return std::nullopt;
    }

    if (spec.type != InstallerSpec::Type::Msi && !Fs::isAbsolute(command.program))
    {
        *why = "the uninstaller must be an absolute path, not looked up on PATH";

        return std::nullopt;
    }

    return command;
}

ExternalResult ExternalInstaller::uninstall(const InstallerSpec& spec, const std::string& file,
                                            const std::string& sha256, std::int64_t size, const std::string& os,
                                            const Host& host)
{
    ExternalResult res;

    if (uninstallUsesFile(spec) && !matchesManifest(file, sha256, size))
    {
        res.error = "the installer kept for uninstalling is gone or changed; not running it";
        return res;
    }

    std::string why;
    const auto cmd = uninstallCommand(spec, file, os, &why);

    if (!cmd)
    {
        res.error = why;
        return res;
    }

    return execute(*cmd, spec, os, host);
}

} // namespace updraft::agent
