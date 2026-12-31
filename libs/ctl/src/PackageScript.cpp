#include "PackageScript.h"

#include "updraft/package/Package.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/RunOptions.h"
#include "updraft/uds/SystemContext.h"

using namespace updraft;

std::optional<PackageScript> PackageScript::read(const std::string& pkgPath, const std::string& workDir,
                                                 std::string* why)
{
    const auto extracted = pkg::Package::extract(pkgPath, workDir);

    if (!extracted)
    {
        *why = pkgPath + ": " + extracted.error().message;

        return std::nullopt;
    }

    std::string perr;
    const auto prog = uds::Program::parse(extracted->installScript, &perr);

    if (!prog)
    {
        *why = pkgPath + ": install script: " + perr;

        return std::nullopt;
    }

    PackageScript script;
    script.product = prog->product;
    script.name = prog->name;
    script.version = prog->version;
    script.target = prog->target;
    script.macBundleId = prog->macBundleId;
    script.wizardIcon = prog->wizardIcon;
    script.payloadDir = extracted->payloadDir;
    script.admin = prog->execLevel == "admin";
    script.m_program = std::make_shared<const uds::Program>(*prog);

    return script;
}

std::string PackageScript::linuxRootInstallDir(std::string* why) const
{
    uds::SystemContext context;
    context.home = std::string("/root");
    context.temp = std::string("/tmp");
    context.programFiles = context.programFiles64 = context.appDirAdmin = std::string("/opt");
    context.appDirUser = std::string("/root/.local/opt");
    context.appData = std::string("/root/.config");
    context.localAppData = std::string("/root/.local/share");
    context.desktop = std::string("/root/Desktop");
    context.startMenuPrograms = context.localAppData + std::string("/applications");
    context.commonStartMenuPrograms = std::string("/usr/local/share/applications");
    context.programData = std::string("/var/lib");
    uds::RunOptions ro;
    ro.system = context;
    ro.allowForeignTarget = true;

    return uds::Interpreter::defaultInstallDir(*m_program, ro, why);
}
