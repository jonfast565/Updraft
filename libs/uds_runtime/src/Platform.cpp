#include "Platform.h"

#include "updraft/uds/FsUtil.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>

namespace updraft::uds {

bool runServiceControl(const QString &program, const QStringList &args, QString *err)
{
    QProcess p;
    p.start(program, args);
    if (!p.waitForFinished(60000) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
        if (err) *err = QStringLiteral("%1 %2 failed: %3").arg(program, args.join(u' '), QString::fromUtf8(p.readAllStandardError()).trimmed());
        return false;
    }
    return true;
}

QJsonObject osCommandsUndo(const QList<QStringList> &cmds)
{
    QJsonArray arr;
    for (const QStringList &c : cmds) arr.append(QJsonArray::fromStringList(c));
    return {{"k", "os_cmd"}, {"cmds", arr}};
}

QString applyOsCommands(const QJsonObject &a)
{
    QStringList errors;
    for (const QJsonValue &v : a.value(u"cmds").toArray()) {
        QStringList c;
        for (const QJsonValue &s : v.toArray()) c << s.toString();
        if (c.isEmpty()) continue;
        QString err;
        if (!runServiceControl(c.first(), c.mid(1), &err)) errors << err;
    }
    return errors.join(u'\n');
}

QString applyServiceRemove(const QJsonObject &a)
{
    const QString root = a.value(u"root").toString(), name = a.value(u"name").toString();
    QString err;
    if (root.isEmpty()) {
        if (!kWindowsNative) return QStringLiteral("service removal needs native Windows support");
        return runServiceControl(QStringLiteral("sc.exe"), {QStringLiteral("delete"), name}, &err) ? QString() : err;
    }
    std::string why;
    const auto reg = Registry::open(root.toStdString(), &why);
    if (!reg) return QString::fromStdString(why);
    return reg->removeTree("HKLM\\SYSTEM\\CurrentControlSet\\Services\\" + name.toStdString(), &why) ? QString() : QString::fromStdString(why);
}

// ---------- LaunchServices (macOS) ----------

namespace launchservices {

namespace {
QString standIn(const QString &root) { return root + QStringLiteral("/launchservices.json"); }
QJsonObject load(const QString &root)
{
    QFile f(standIn(root));
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject{};
}
bool save(const QString &root, const QJsonObject &o, QString *err)
{
    return fsu::writeFile(standIn(root), QJsonDocument(o).toJson(), 0644, err);
}
} // namespace

bool registerApp(const QString &root, const QString &appPath, QString *err)
{
    if (root.isEmpty()) return macRegisterApp(appPath, err);
    QJsonObject o = load(root);
    QJsonArray reg = o.value(u"registered").toArray();
    if (!reg.contains(appPath)) reg.append(appPath);
    o.insert(QStringLiteral("registered"), reg);
    return save(root, o, err);
}

QString defaultHandler(const QString &root, const QString &ext)
{
    if (root.isEmpty()) return macDefaultHandler(ext);
    return load(root).value(u"defaults").toObject().value(ext.toLower()).toString();
}

bool setDefaultHandler(const QString &root, const QString &ext, const QString &bundleId, QString *err, bool *pending)
{
    if (pending) *pending = false;
    if (root.isEmpty()) return macSetDefaultHandler(ext, bundleId, err, pending);
    QJsonObject o = load(root);
    QJsonObject d = o.value(u"defaults").toObject();
    if (bundleId.isEmpty()) d.remove(ext.toLower()); else d.insert(ext.toLower(), bundleId);
    o.insert(QStringLiteral("defaults"), d);
    return save(root, o, err);
}

QJsonObject undoDefault(const QString &root, const QString &ext, const QString &previous)
{
    return {{"k", "ls_default"}, {"root", root}, {"ext", ext}, {"bundle", previous}};
}

QString applyUndo(const QJsonObject &a)
{
    const QString root = a.value(u"root").toString(), ext = a.value(u"ext").toString(), prev = a.value(u"bundle").toString();
    if (root.isEmpty() && prev.isEmpty()) return {};   // the real system cannot "unset" a default; the app's removal does
    QString err;
    return setDefaultHandler(root, ext, prev, &err) ? QString() : err;
}

} // namespace launchservices

#if !defined(Q_OS_MACOS)
bool macRegisterApp(const QString &, QString *err) { if (err) *err = QStringLiteral("LaunchServices is only available on macOS"); return false; }
QString macDefaultHandler(const QString &) { return {}; }
bool macSetDefaultHandler(const QString &, const QString &, QString *err, bool *) { if (err) *err = QStringLiteral("LaunchServices is only available on macOS"); return false; }
#endif

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN))
void broadcastEnvironmentChange() {}
void notifyAssociationsChanged() {}

bool writeWindowsShortcut(const QString &, const QString &, const QString &, const QString &, const QString &, const QString &, QString *err)
{
    if (err) *err = QStringLiteral("Windows shortcuts need a build with UPDRAFT_WINDOWS_SUPPORT=ON on Windows");
    return false;
}
#endif

} // namespace updraft::uds
