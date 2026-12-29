#include "LinuxPackage.h"

#include "Spec.h"
#include "updraft/base/Text.h"
#include "updraft/installers/LinuxNames.h"

namespace updraft::nativepkg
{

using base::Text;
using installers::LinuxNames;
using installers::PackedFile;

std::vector<std::string> LinuxPackage::silentSetupArguments(const std::vector<std::string>& sets,
                                                            const std::string& sections)
{
    std::vector<std::string> list{ "/S" };

    for (const std::string& s : sets)
    {
        list.push_back("--set");
        list.push_back(Text::shellQuote(s));
    }

    if (!sections.empty())
    {
        list.push_back("--sections");
        list.push_back(Text::shellQuote(sections));
    }

    return list;
}

std::string LinuxPackage::setupDirFor(const std::string& product)
{
    return "/usr/lib/updraft/setup/" + LinuxNames::package(product);
}

std::vector<PackedFile> LinuxPackage::payloadFiles(const Spec& s)
{
    const std::string dir = setupDirFor(s.product);

    std::vector<PackedFile> files =
    {
        PackedFile::folder(dir), PackedFile::text(dir + "/updraft-setup", s.stub, 0755),
        PackedFile::text(dir + "/setup.upkg", s.upkg)
    };

    if (!s.signature.empty())
    {
        files.push_back(PackedFile::text(dir + "/setup.upkg.sig", s.signature));
    }

    if (!s.agentConfig.empty())
    {
        files.push_back(PackedFile::text(dir + "/agent.json", s.agentConfig, 0600));
    }

    return files;
}

installers::LinuxContents LinuxPackage::contents(const Spec& s)
{
    installers::LinuxContents out;
    out.name = LinuxNames::package(s.product);
    out.version = LinuxNames::version(s.version);
    out.arch = s.arch;
    out.summary = s.description;
    out.maintainer = s.maintainer;
    out.files = payloadFiles(s);
    out.afterInstall = postInstallBody(s);
    out.beforeRemove = preRemoveBody(s);
    out.compressed = false; // the .upkg inside is zstd already

    return out;
}

// UPDRAFT_PKG_ROOT is a test hook: it prefixes every path so the scripts can run unprivileged against a scratch tree.
std::string LinuxPackage::scriptPreamble(const Spec& s)
{
    return "ROOT=\"${UPDRAFT_PKG_ROOT:-}\"\nD=\"$ROOT" + setupDirFor(s.product) + "\"\nLOG=\"$ROOT/var/log/updraft/" +
           LinuxNames::package(s.product) + "\"\n";
}

std::string LinuxPackage::postInstallBody(const Spec& s)
{
    std::string text = scriptPreamble(s);
    text += "mkdir -p \"$ROOT/var/log/updraft\"\n";

    if (!s.agentConfig.empty())
    {
        text += "# enroll this machine: an agent config that is already there is never replaced\n"
                "if [ -f \"$D/agent.json\" ] && [ ! -e \"$ROOT/etc/updraft/agent.json\" ]; then\n"
                "  mkdir -p \"$ROOT/etc/updraft\"\n"
                "  cp \"$D/agent.json\" \"$ROOT/etc/updraft/agent.json\"\n"
                "  chmod 600 \"$ROOT/etc/updraft/agent.json\"\n"
                "fi\n";
    }

    text += "\"$D/updraft-setup\" --package \"$D/setup.upkg\" --log \"$LOG-setup.log\" " +
            Text::join(silentSetupArguments(s.sets, s.sections), " ") + "\n";
    return text;
}

std::string LinuxPackage::preRemoveBody(const Spec& s)
{
    if (s.instDir.empty())
    {
        return ":\n";
    }

    return scriptPreamble(s) + "\"$D/updraft-setup\" --uninstall " + Text::shellQuote(s.instDir) +
           " /S --log \"$LOG-uninstall.log\" || echo \"updraft: the product could not be fully removed (see $LOG-uninstall.log)\" >&2\n";
}

} // namespace updraft::nativepkg
