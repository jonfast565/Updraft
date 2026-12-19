#include "PackageScript.h"

#include "updraft/core/QtText.h"
#include "updraft/package/Package.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Program.h"
#include "updraft/uds/SystemContext.h"

#include <QJsonDocument>
#include <QJsonObject>

using namespace updraft;

std::optional<PackageScript> PackageScript::read(const std::string &pkgPath, const std::string &workDir, std::string *why)
{
    const auto c = pkg::Package::extract(pkgPath, workDir);
    if (!c) { *why = pkgPath + ": " + c.error().message; return std::nullopt; }
    QString perr;
    const auto prog = uds::Program::fromJson(QJsonDocument::fromJson(QtBytes::fromStd(c->installScript)).object(), &perr);
    if (!prog) { *why = pkgPath + ": install script: " + perr.toStdString(); return std::nullopt; }
    PackageScript s;
    s.product = prog->product.toStdString();
    s.name = prog->name.toStdString();
    s.version = prog->version.toStdString();
    s.target = prog->target.toStdString();
    s.macBundleId = prog->macBundleId.toStdString();
    s.wizardIcon = prog->wizardIcon.toStdString();
    s.payloadDir = c->payloadDir;
    s.admin = prog->execLevel == u"admin";
    s.m_program = std::make_shared<const uds::Program>(*prog);
    return s;
}

std::string PackageScript::linuxRootInstallDir(std::string *why) const
{
    uds::SystemContext c;
    c.home = QStringLiteral("/root");
    c.temp = QStringLiteral("/tmp");
    c.programFiles = c.programFiles64 = c.appDirAdmin = QStringLiteral("/opt");
    c.appDirUser = QStringLiteral("/root/.local/opt");
    c.appData = QStringLiteral("/root/.config");
    c.localAppData = QStringLiteral("/root/.local/share");
    c.desktop = QStringLiteral("/root/Desktop");
    c.startMenuPrograms = c.localAppData + QStringLiteral("/applications");
    c.commonStartMenuPrograms = QStringLiteral("/usr/local/share/applications");
    c.programData = QStringLiteral("/var/lib");
    uds::RunOptions ro;
    ro.system = c;
    ro.allowForeignTarget = true;
    QString err;
    const QString dir = uds::Interpreter::defaultInstallDir(*m_program, ro, &err);
    *why = err.toStdString();
    return dir.toStdString();
}
