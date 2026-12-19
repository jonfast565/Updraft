// Platform integration ops: registry, shortcuts, file associations, services, Add/Remove Programs, system queries.
#include "updraft/core/QtJson.h"
#include "QtOpView.h"
#include "updraft/core/QtText.h"
#include "updraft/base/Xml.h"
// Each op picks its behaviour from the *script's* target OS (env.os); Windows-targeted scripts run against the
// SystemContext's registry store in sandboxes and against the real system only in UPDRAFT_WINDOWS_SUPPORT builds.
#include "BuiltinOps.h"
#include "Platform.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/uds/SystemRules.h"
#include "updraft/uds/Undo.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QUrl>
#include <QSysInfo>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace updraft::uds {

namespace {

bool sandboxed(const QtEnv &env) { return Reg::sandboxed(env.env); }

// A Windows-targeted op needs either a sandbox (file-backed stand-in) or a native Windows build.
QString needNativeOrSandbox(const QtEnv &env) { return QString::fromStdString(Reg::needNativeOrSandbox(env.env)); }

// ---------- registry ----------

// An open registry store, spoken to in the ops' Qt strings.
struct RegCtx {
    std::unique_ptr<RegistryStore> store;
    std::string root;

    bool get(const QString &key, const QString &name, RegValue *v) const { return store->get(key.toStdString(), name.toStdString(), v); }
    bool keyExists(const QString &key) const { return store->keyExists(key.toStdString()); }
    bool set(const QString &key, const QString &name, const RegValue &v, QString *err) const
    {
        return carry(err, [&](std::string *e) { return store->set(key.toStdString(), name.toStdString(), v, e); });
    }
    bool removeValue(const QString &key, const QString &name, QString *err) const
    {
        return carry(err, [&](std::string *e) { return store->removeValue(key.toStdString(), name.toStdString(), e); });
    }
    bool removeTree(const QString &key, QString *err) const
    {
        return carry(err, [&](std::string *e) { return store->removeTree(key.toStdString(), e); });
    }
    void removeKeyIfEmpty(const QString &key) const { store->removeKeyIfEmpty(key.toStdString()); }
    Undo::List valueUndo(const QString &key, const QString &name, const RegValue *old, bool keyExisted) const
    {
        return {Registry::valueUndo(root, key.toStdString(), name.toStdString(), old, keyExisted)};
    }
    Undo::List treeUndo(const QString &key) const { return {Registry::treeUndo(root, store->snapshot(key.toStdString()))}; }

    template <typename F>
    static bool carry(QString *err, F &&f)
    {
        std::string e;
        const bool ok = f(&e);
        if (!ok && err) *err = QString::fromStdString(e);
        return ok;
    }
};

bool openReg(QtEnv &env, RegCtx *c, QString *err)
{
    *err = needNativeOrSandbox(env);
    if (!err->isEmpty()) return false;
    c->root = env.sys.sysRoot;
    std::string why;
    c->store = Registry::open(c->root, &why);
    if (!c->store) *err = QString::fromStdString(why);
    return bool(c->store);
}

// The std platform helpers, spoken to in the ops' Qt strings.
bool runCommand(const QString &program, const QStringList &args, QString *err)
{
    std::string e;
    const bool ok = SystemCommand::run(program.toStdString(), QtText::toStd(args), &e);
    if (!ok && err) *err = QString::fromStdString(e);
    return ok;
}

QString lsDefault(const QString &root, const QString &ext) { return QString::fromStdString(LaunchServices::defaultHandler(root.toStdString(), ext.toStdString())); }

bool lsSetDefault(const QString &root, const QString &ext, const QString &bundleId, QString *err, bool *pending)
{
    std::string e;
    const bool ok = LaunchServices::setDefaultHandler(root.toStdString(), ext.toStdString(), bundleId.toStdString(), &e, pending);
    if (!ok && err) *err = QString::fromStdString(e);
    return ok;
}

Undo::List lsUndo(const QString &root, const QString &ext, const QString &previous)
{
    return {LaunchServices::undoDefault(root.toStdString(), ext.toStdString(), previous.toStdString())};
}

RegValue rv(const char *type, const QString &data) { return {type, data.toStdString()}; }
QString text(const std::string &s) { return QString::fromStdString(s); }

// Journaled single value write. Returns false with `out` set when the op must stop.
// `owned`: uninstall removes the value only while it still holds what was written here (shared values such as an
// extension's default ProgId, which another program may have taken over since).
bool regPut(QtEnv &env, const QString &op, const QString &key, const QString &name, const RegValue &v, OpOutcome *out, bool owned = false)
{
    return Reg::put(env, op.toStdString(), key.toStdString(), name.toStdString(), v, out, owned);
}

// ---------- journaled text file helper (DRY for desktop files, plists, units, json records) ----------

OpOutcome writeJournaled(QtEnv &env, const QString &op, const QString &path, const QByteArray &data, int mode)
{
    return JournaledFile::write(env, op.toStdString(), path.toStdString(), std::string_view(data.constData(), std::size_t(data.size())), mode);
}

// ---------- shortcuts ----------

OpOutcome opCreateShortcut(QtEnv &env, const QtArgs &a)
{
    QString path = env.path(a.a[0]);
    const QString target = env.path(a.a[1]);
    const QString args = a.a.value(2);
    const QString icon = a.flagValue("icon"), desc = a.flagValue("desc"), workDir = a.flagValue("workdir");
    for (const QString &v : {path, target, args, icon, desc, workDir})
        if (SystemRules::hasControlChars(v.toStdString())) return OpOutcome::fail(QStringLiteral("CreateShortcut: a value contains a control character"));
    QStringList argv{target};
    if (!args.trimmed().isEmpty()) argv += QProcess::splitCommand(args);
    if (env.os == u"linux") {
        if (!path.endsWith(u".desktop")) path += QStringLiteral(".desktop");
        const QString name = QFileInfo(path).completeBaseName();
        QStringList exec;
        for (const QString &w : argv) exec << QString::fromStdString(SystemRules::desktopExecArg(w.toStdString()));
        QString text = QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=%2\nTerminal=false\n").arg(name, exec.join(u' '));
        if (!icon.isEmpty()) text += QStringLiteral("Icon=%1\n").arg(env.path(icon));
        if (!desc.isEmpty()) text += QStringLiteral("Comment=%1\n").arg(desc);
        if (!workDir.isEmpty()) text += QStringLiteral("Path=%1\n").arg(env.path(workDir));
        return writeJournaled(env, QStringLiteral("CreateShortcut"), path, text.toUtf8(), 0755);
    }
    if (env.os == u"macos" && target.endsWith(u".app", Qt::CaseInsensitive) && args.trimmed().isEmpty()) {
        // An app bundle: a symbolic link, which Finder, Launchpad and the Dock treat like the app itself.
        if (path == target) return {};   // installed right there already
        if (fsu::existsAny(path)) {
            if (QFileInfo(path).isSymLink() && fsu::readLink(path) == target) { env.logInstall(QStringLiteral("symlink"), path); return {}; }
            return OpOutcome::fail(QStringLiteral("%1 already exists").arg(path));
        }
        Undo::List undoList;
        QStringList created;
        env.addDirUndo(QFileInfo(path).absolutePath(), &undoList, &created);
        undoList.push_back(Undo::removeFile(path.toStdString()));
        if (!env.record(QStringLiteral("CreateShortcut"), {path, target}, undoList)) return env.abortOutcome();
        QString err;
        if (!fsu::ensureParent(path, &err) || !fsu::makeSymlink(target, path, &err)) return OpOutcome::fail(err);
        env.done();
        for (const QString &d : created) env.logInstall(QStringLiteral("dir"), d);
        env.logInstall(QStringLiteral("symlink"), path);
        return {};
    }
    if (env.os == u"macos") {
        if (!path.endsWith(u".command")) path += QStringLiteral(".command");
        QStringList words;
        for (const QString &w : argv) words << QString::fromStdString(SystemRules::shellArg(w.toStdString()));
        const QString text = QStringLiteral("#!/bin/sh\nexec %1 \"$@\"\n").arg(words.join(u' '));
        return writeJournaled(env, QStringLiteral("CreateShortcut"), path, text.toUtf8(), 0755);
    }
    // windows
    if (const QString why = needNativeOrSandbox(env); !why.isEmpty()) return OpOutcome::fail(why);
    if (!path.endsWith(u".lnk")) path += QStringLiteral(".lnk");
    if (!sandboxed(env)) {
        bool existed = false;
        OpOutcome out;
        if (!env.beginWrite(QStringLiteral("CreateShortcut"), {path}, path, &existed, &out)) return out;
        QString err;
        if (!fsu::ensureParent(path, &err)) return OpOutcome::fail(err);   // e.g. a Start Menu folder of its own
        std::string why;
        if (!WindowsShell::writeShortcut(path.toStdString(), target.toStdString(), args.toStdString(), icon.isEmpty() ? std::string() : env.path(icon).toStdString(),
                                         desc.toStdString(), workDir.isEmpty() ? std::string() : env.path(workDir).toStdString(), &why))
            return OpOutcome::fail(QString::fromStdString(why));
        env.done();
        env.logInstall(QStringLiteral("file"), path);
        return {};
    }
    // sandbox stand-in: a readable text record at the .lnk path
    const QString text = QStringLiteral("[updraft-shortcut]\ntarget=%1\nargs=%2\nicon=%3\ndescription=%4\n").arg(target, args, icon, desc);
    return writeJournaled(env, QStringLiteral("CreateShortcut"), path, text.toUtf8(), -1);
}

// ---------- file associations ----------

// Letters and digits only (ProgIds, registry key names, desktop file ids).
QString alnum(const QString &s)
{
    QString out;
    for (const QChar c : s)
        if (c.unicode() < 128 && c.isLetterOrNumber()) out += c;
    return out;
}

// The product's name as used in ProgIds and registry paths: ASCII letters/digits, starting with a letter.
QString appBase(const QtEnv &env)
{
    QString b = alnum(QString::fromStdString(env.prog.product.empty() ? env.prog.name : env.prog.product));
    if (b.isEmpty() || !b.at(0).isLetter()) b.prepend(QStringLiteral("App"));
    return b;
}

// "<Product>.<ext>": no spaces, starts with a letter, at most 39 characters (the Windows ProgId rules).
QString defaultProgId(const QtEnv &env, const QString &ext)
{
    const QString e = alnum(ext).toLower();
    return appBase(env).left(39 - 1 - int(e.size())) + u'.' + e;
}

// The name Windows lists the program under in Default Apps. It is both the RegisteredApplications value name and the
// registeredAppUser / registeredAppMachine argument of the ms-settings link, so both come from here.
QString registeredAppName(const QtEnv &env)
{
    QString n = QString::fromStdString(env.prog.name.empty() ? env.prog.product : env.prog.name);
    n.remove(u'\\');
    return n.trimmed().isEmpty() ? appBase(env) : n.trimmed();
}

QString winPath(QString p) { return p.replace(u'/', u'\\'); }

// Windows "IT policy" default associations: an XML file named by
// HKLM\SOFTWARE\Policies\Microsoft\Windows\System\DefaultAssociationsConfiguration, applied at each user's next sign-in.
// Empty with *error when the existing file does not parse (the other entries in it would be lost) or a value cannot
// be carried in XML.
QByteArray mergeDefaultAssociations(const QString &file, const QString &ext, const QString &progId, const QString &app, QString *error)
{
    QMap<QString, QPair<QString, QString>> entries;   // .ext -> (ProgId, ApplicationName)
    base::XmlElement old;
    std::string why;
    if (QFile in(file); in.open(QIODevice::ReadOnly)) {
        if (!base::Xml::read(in.readAll().toStdString(), &old, &why)) {
            *error = QStringLiteral("%1 is not valid XML (%2); it is not replaced").arg(file, QString::fromStdString(why));
            return {};
        }
        const auto attr = [](const base::XmlElement &e, const char *k) { const std::string *v = e.attribute(k); return v ? QString::fromStdString(*v) : QString(); };
        for (const base::XmlElement &e : old.children)
            if (e.name == "Association") entries.insert(attr(e, "Identifier").toLower(), {attr(e, "ProgId"), attr(e, "ApplicationName")});
    }
    entries.insert(ext.toLower(), {progId, app});
    base::XmlElement root{"DefaultAssociations", {}, {}, {}};
    for (auto it = entries.cbegin(); it != entries.cend(); ++it)
        root.add("Association").set("Identifier", it.key().toStdString()).set("ProgId", it.value().first.toStdString()).set("ApplicationName", it.value().second.toStdString());
    const std::string xml = base::Xml::write(root, &why);
    if (xml.empty()) *error = QString::fromStdString(why);
    return QByteArray::fromStdString(xml);
}

OpOutcome windowsFileAssoc(QtEnv &env, const QtArgs &a, const QString &ext, const QString &command, const QString &desc, const QString &progId)
{
    const bool policy = a.flag("policy");
    if (policy && env.prog.execLevel != "admin")
        return OpOutcome::fail(QStringLiteral("RegisterFileAssoc /policy needs `RequestExecutionLevel admin` (it writes a machine-wide policy)"));
    const bool machine = a.flag("machine") || policy;
    const QString hive = machine ? QStringLiteral("HKLM") : QStringLiteral("HKCU");
    const QString classes = hive + QStringLiteral("\\Software\\Classes");
    const QString op = QStringLiteral("RegisterFileAssoc");
    OpOutcome out;
    QString icon = a.flagValue("icon");
    icon = icon.isEmpty() ? winPath(QProcess::splitCommand(command).value(0)) + QStringLiteral(",0") : winPath(env.path(icon));
    if (SystemRules::hasControlChars(icon.toStdString())) return OpOutcome::fail(QStringLiteral("RegisterFileAssoc: a value contains a control character"));

    // the ProgId: what opening a file runs, its icon, its description
    if (!regPut(env, op, classes + u'\\' + progId, {}, rv("sz", desc), &out)) return out;
    if (!regPut(env, op, classes + u'\\' + progId + QStringLiteral("\\DefaultIcon"), {}, rv("sz", icon), &out)) return out;
    if (!regPut(env, op, classes + u'\\' + progId + QStringLiteral("\\shell\\open\\command"), {}, rv("sz", command), &out)) return out;
    // the extension's own default: only taken when no other program has it (a user's or another program's choice stays)
    {
        RegCtx c;
        QString err;
        if (!openReg(env, &c, &err)) return OpOutcome::fail(err);
        RegValue cur;
        const bool had = c.get(classes + u'\\' + ext, {}, &cur) && !cur.data.empty();
        if (!had || text(cur.data).compare(progId, Qt::CaseInsensitive) == 0) {
            if (!regPut(env, op, classes + u'\\' + ext, {}, rv("sz", progId), &out, true)) return out;
        } else {
            env.note(QStringLiteral("%1 files already open with %2; %3 is offered under \"Open with\"").arg(ext, text(cur.data), registeredAppName(env)));
        }
    }
    // listed under "Open with" (after the extension's own value: undo and uninstall run backwards, so the key that
    // value may have created is emptied last and removed with it)
    if (!regPut(env, op, classes + u'\\' + ext + QStringLiteral("\\OpenWithProgids"), progId, rv("sz", QString()), &out)) return out;
    // Default Apps: Capabilities + RegisteredApplications
    const QString capsRel = QStringLiteral("Software\\%1\\Capabilities").arg(appBase(env));
    const QString caps = hive + u'\\' + capsRel;
    if (!regPut(env, op, caps, QStringLiteral("ApplicationName"), rv("sz", registeredAppName(env)), &out)) return out;
    if (!regPut(env, op, caps, QStringLiteral("ApplicationDescription"), rv("sz", desc), &out)) return out;
    if (!regPut(env, op, caps + QStringLiteral("\\FileAssociations"), ext, rv("sz", progId), &out)) return out;
    if (!regPut(env, op, hive + QStringLiteral("\\Software\\RegisteredApplications"), registeredAppName(env), rv("sz", capsRel), &out)) return out;

    if (policy) {
        const QString file = QtText::fromStd(env.sys.programData) + QStringLiteral("/%1/DefaultAssociations.xml").arg(appBase(env));
        const QString polKey = QStringLiteral("HKLM\\SOFTWARE\\Policies\\Microsoft\\Windows\\System");
        const QString polName = QStringLiteral("DefaultAssociationsConfiguration");
        RegCtx c;
        QString err;
        if (!openReg(env, &c, &err)) return OpOutcome::fail(err);
        RegValue cur;
        if (c.get(polKey, polName, &cur) && !cur.data.empty() && text(cur.data).compare(winPath(file), Qt::CaseInsensitive) != 0)
            return OpOutcome::fail(QStringLiteral("a default-associations policy is already configured (%1); it is not replaced").arg(text(cur.data)));
        const QByteArray merged = mergeDefaultAssociations(file, ext, progId, registeredAppName(env), &err);
        if (merged.isEmpty()) return OpOutcome::fail(err);
        OpOutcome w = writeJournaled(env, op, file, merged, 0644);
        if (!w.ok || w.crash) return w;
        if (!regPut(env, op, polKey, polName, rv("sz", winPath(file)), &out)) return out;
        env.note(QStringLiteral("%1 will open %2 files for every user from their next sign-in (Windows default-associations policy)").arg(registeredAppName(env), ext));
    } else if (a.flag("default")) {
        // Windows 10/11 only let the user choose the default app: hand them the Settings page for this program
        const QString url = QStringLiteral("ms-settings:defaultapps?%1=%2")
                                .arg(machine ? QStringLiteral("registeredAppMachine") : QStringLiteral("registeredAppUser"),
                                     QString::fromLatin1(QUrl::toPercentEncoding(registeredAppName(env))));
        env.followUps << QStringLiteral("default-apps ") + url;
    }
    if (!sandboxed(env)) WindowsShell::notifyAssociationsChanged();
    return {};
}

// [Default Applications] in a mimeapps.list: sets `mime` to `value` ("" removes the line). With `onlyIfCurrent`, does
// nothing unless the current value is that (uninstall: the user may have picked another app since).
// *previous gets the value it replaced. Journaled (the file is backed up), not logged as an installed file.
bool setMimeDefault(QtEnv &env, const QString &op, const QString &file, const QString &mime, const QString &value,
                    const QString &onlyIfCurrent, QString *previous, OpOutcome *out)
{
    QStringList lines;
    {
        QFile f(file);
        if (f.open(QIODevice::ReadOnly)) lines = QString::fromUtf8(f.readAll()).split(u'\n');
        if (!lines.isEmpty() && lines.last().isEmpty()) lines.removeLast();
    }
    int group = -1, at = -1, end = int(lines.size());
    for (int i = 0; i < lines.size(); ++i) {
        const QString t = lines[i].trimmed();
        if (t.startsWith(u'[')) {
            if (group >= 0) { end = i; break; }
            if (t == u"[Default Applications]") group = i;
            continue;
        }
        if (group >= 0 && t.section(u'=', 0, 0).trimmed() == mime) at = i;
    }
    const QString cur = at >= 0 ? lines[at].section(u'=', 1).trimmed() : QString();
    if (previous) *previous = cur;
    auto same = [](QString x, QString y) { x.remove(u';'); y.remove(u';'); return x.trimmed() == y.trimmed(); };
    if (!onlyIfCurrent.isEmpty() && !same(cur, onlyIfCurrent)) return true;
    if (same(cur, value)) return true;
    if (value.isEmpty()) { if (at >= 0) lines.removeAt(at); }
    else if (at >= 0) lines[at] = mime + u'=' + value;
    else if (group >= 0) lines.insert(end, mime + u'=' + value);
    else { if (!lines.isEmpty()) lines << QString(); lines << QStringLiteral("[Default Applications]") << mime + u'=' + value; }
    bool existed = false;
    if (!env.beginWrite(op, {file, mime}, file, &existed, out)) return false;
    QString err;
    if (!fsu::writeFile(file, (lines.join(u'\n') + u'\n').toUtf8(), 0644, &err)) { *out = OpOutcome::fail(err); return false; }
    env.done();
    return true;
}

OpOutcome linuxFileAssoc(QtEnv &env, const QtArgs &a, const QString &ext, const QString &command, const QString &desc, const QString &progId)
{
    const QString desktopId = progId + QStringLiteral(".desktop");
    const QString apps = QtText::fromStd(env.sys.home) + QStringLiteral("/.local/share/applications/") + desktopId;
    const QString mimeXml = QtText::fromStd(env.sys.home) + QStringLiteral("/.local/share/mime/packages/") + progId + QStringLiteral(".xml");
    const QString mime = a.flagValue("mime").isEmpty() ? QStringLiteral("application/x-") + ext.mid(1).toLower() : a.flagValue("mime");
    static const QRegularExpression validMime(QRegularExpression::anchoredPattern(QStringLiteral("[a-z0-9.+-]+/[A-Za-z0-9.+_-]+")));
    if (!validMime.match(mime).hasMatch()) return OpOutcome::fail(QStringLiteral("invalid MIME type '%1'").arg(mime));
    QStringList exec;
    for (const QString &w : QProcess::splitCommand(command)) exec << QString::fromStdString(SystemRules::desktopExecArg(w.toStdString()));
    QString desktop = QStringLiteral("[Desktop Entry]\nType=Application\nName=%1\nExec=%2 %f\nMimeType=%3;\nNoDisplay=true\n").arg(desc, exec.join(u' '), mime);
    if (!a.flagValue("icon").isEmpty()) desktop += QStringLiteral("Icon=%1\n").arg(env.path(a.flagValue("icon")));
    base::XmlElement info{"mime-info", {{"xmlns", "http://www.freedesktop.org/standards/shared-mime-info"}}, {}, {}};
    base::XmlElement &type = info.add("mime-type").set("type", mime.toStdString());
    type.add("comment", desc.toStdString());
    type.add("glob").set("pattern", "*" + ext.toStdString());
    std::string why;
    const QByteArray xml = QByteArray::fromStdString(base::Xml::write(info, &why));
    if (xml.isEmpty()) return OpOutcome::fail(QStringLiteral("RegisterFileAssoc: %1").arg(QString::fromStdString(why)));
    OpOutcome r = writeJournaled(env, QStringLiteral("RegisterFileAssoc"), apps, desktop.toUtf8(), 0644);
    if (!r.ok || r.crash) return r;
    r = writeJournaled(env, QStringLiteral("RegisterFileAssoc"), mimeXml, xml, 0644);
    if (!r.ok || r.crash) return r;
    if (a.flag("default")) {
        // the user's own choice list (XDG): this user only, which is also where the desktop file lives
        const QString list = QtText::fromStd(env.sys.home) + QStringLiteral("/.config/mimeapps.list");
        QString previous;
        OpOutcome out;
        if (!setMimeDefault(env, QStringLiteral("RegisterFileAssoc"), list, mime, desktopId + u';', {}, &previous, &out)) return out;
        env.logInstall(QStringLiteral("mime_default"), list,
                       QString::fromUtf8(QJsonDocument(QJsonObject{{"mime", mime}, {"ours", desktopId + u';'}, {"previous", previous}}).toJson(QJsonDocument::Compact)));
    }
    if (!sandboxed(env)) {   // best effort: refresh the databases so the association takes effect now
        QString ignore;
        runCommand(QStringLiteral("update-mime-database"), {QtText::fromStd(env.sys.home) + QStringLiteral("/.local/share/mime")}, &ignore);
        runCommand(QStringLiteral("update-desktop-database"), {QFileInfo(apps).absolutePath()}, &ignore);
    }
    return {};
}

OpOutcome macFileAssoc(QtEnv &env, const QtArgs &a, const QString &ext, const QString &command)
{
    const QString bundleId = a.flagValue("bundleid");
    static const QRegularExpression validId(QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9-]+(\\.[A-Za-z0-9-]+)+")));
    if (!validId.match(bundleId).hasMatch())
        return OpOutcome::fail(QStringLiteral("RegisterFileAssoc on macOS needs /bundleid with the app's CFBundleIdentifier (got '%1')").arg(bundleId));
    const QString app = env.path(command);
    if (!app.endsWith(u".app", Qt::CaseInsensitive)) return OpOutcome::fail(QStringLiteral("RegisterFileAssoc on macOS takes the installed .app bundle, not '%1'").arg(command));
    const QString root = sandboxed(env) ? QtText::fromStd(env.sys.sysRoot) : QString();
    if (root.isEmpty() && !QFileInfo(app).isDir()) return OpOutcome::fail(QStringLiteral("%1 is not installed").arg(app));
    // The app's Info.plist declares the document types it opens (CFBundleDocumentTypes); registering makes
    // LaunchServices read it now rather than whenever Finder notices the app.
    // Read the current handler first: for a type nobody has chosen a default for, registering an app that claims it
    // makes that app the handler at once, and the earlier one would never be restored on uninstall.
    const QString previous = a.flag("default") ? lsDefault(root, ext) : QString();
    QString err;
    if (std::string why; !LaunchServices::registerApp(root.toStdString(), app.toStdString(), &why)) return OpOutcome::fail(QString::fromStdString(why));
    if (!a.flag("default")) return {};
    if (previous == bundleId) return {};
    if (!env.record(QStringLiteral("RegisterFileAssoc"), {ext, bundleId}, lsUndo(root, ext, previous))) return env.abortOutcome();
    bool pending = false;
    if (!lsSetDefault(root, ext, bundleId, &err, &pending)) return OpOutcome::fail(err);
    env.done();
    if (pending)
        env.note(QStringLiteral("macOS asked to confirm opening %1 files with %2; it changes once the user confirms").arg(ext, bundleId));
    env.logInstall(QStringLiteral("ls_default"), ext,
                   QString::fromUtf8(QJsonDocument(QJsonObject{{"bundle", bundleId}, {"previous", previous}, {"root", root}}).toJson(QJsonDocument::Compact)));
    return {};
}

// RegisterFileAssoc ext command [/desc d] [/icon file] [/progid id] [/mime type] [/bundleid id] [/machine] [/default] [/policy]
OpOutcome opRegisterFileAssoc(QtEnv &env, const QtArgs &a)
{
    QString ext = a.a[0];
    if (!ext.startsWith(u'.')) ext.prepend(u'.');
    static const QRegularExpression valid(QRegularExpression::anchoredPattern(QStringLiteral("\\.[A-Za-z0-9_+-]{1,16}")));
    if (!valid.match(ext).hasMatch() || alnum(ext).isEmpty()) return OpOutcome::fail(QStringLiteral("invalid extension '%1'").arg(a.a[0]));
    const QString command = a.a[1];
    const QString desc = a.flagValue("desc").isEmpty() ? ext.mid(1).toUpper() + QStringLiteral(" file") : a.flagValue("desc");
    for (const QString &v : {command, desc, a.flagValue("icon"), a.flagValue("progid"), a.flagValue("mime"), a.flagValue("bundleid")})
        if (SystemRules::hasControlChars(v.toStdString())) return OpOutcome::fail(QStringLiteral("RegisterFileAssoc: a value contains a control character"));
    QString progId = a.flagValue("progid");
    static const QRegularExpression validProgId(QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z][A-Za-z0-9.]{0,38}")));
    if (progId.isEmpty()) progId = defaultProgId(env, ext);
    else if (!validProgId.match(progId).hasMatch())
        return OpOutcome::fail(QStringLiteral("invalid ProgId '%1' (letters, digits and dots, starting with a letter, at most 39)").arg(progId));
    if (a.flag("policy") && env.os != u"windows") return OpOutcome::fail(QStringLiteral("/policy is Windows-only"));
    if (env.os == u"windows") {
        if (const QString why = needNativeOrSandbox(env); !why.isEmpty()) return OpOutcome::fail(why);
        return windowsFileAssoc(env, a, ext, command, desc, progId);
    }
    if (env.os == u"linux") return linuxFileAssoc(env, a, ext, command, desc, progId);
    if (env.os == u"macos") return macFileAssoc(env, a, ext, command);
    return OpOutcome::fail(QStringLiteral("file associations are not supported on %1").arg(env.os));
}

// ---------- Add/Remove Programs ----------

OpOutcome opAddUninstallEntry(QtEnv &env, const QtArgs &a)
{
    const QString id = a.a[0], name = a.a[1], version = a.a[2], publisher = a.a[3], uninstall = a.a[4];
    static const QRegularExpression validId(QRegularExpression::anchoredPattern(QStringLiteral("[A-Za-z0-9._-]{1,64}")));
    if (!validId.match(id).hasMatch()) return OpOutcome::fail(QStringLiteral("invalid uninstall entry id '%1'").arg(id));
    if (env.os == u"windows") {
        const QString key = QStringLiteral("%1\\Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\%2").arg(a.flag("machine") ? "HKLM" : "HKCU", id);
        OpOutcome out;
        const std::pair<const char *, QString> strs[] = {{"DisplayName", name}, {"DisplayVersion", version}, {"Publisher", publisher},
                                                          {"UninstallString", uninstall}, {"InstallLocation", env.outDir()}};
        for (const auto &[n, v] : strs)
            if (!regPut(env, QStringLiteral("AddUninstallEntry"), key, QString::fromLatin1(n), rv("sz", v), &out)) return out;
        if (!a.flagValue("icon").isEmpty() && !regPut(env, QStringLiteral("AddUninstallEntry"), key, QStringLiteral("DisplayIcon"), rv("sz", env.path(a.flagValue("icon"))), &out)) return out;
        // /modify: Settings and Programs and Features show a Modify (Change) button that runs this command
        // (for example "<setup>" --modify "$INSTDIR"); Windows has no Repair button for programs that are not MSI.
        const QString modify = a.flagValue("modify");
        if (!modify.isEmpty() && !regPut(env, QStringLiteral("AddUninstallEntry"), key, QStringLiteral("ModifyPath"), rv("sz", modify), &out)) return out;
        for (const char *n : {"NoModify", "NoRepair"}) {
            if (!modify.isEmpty() && qstrcmp(n, "NoModify") == 0) continue;
            if (!regPut(env, QStringLiteral("AddUninstallEntry"), key, QString::fromLatin1(n), rv("dword", QStringLiteral("1")), &out)) return out;
        }
        return {};
    }
    const QString dir = env.os == u"macos" ? QtText::fromStd(env.sys.home) + QStringLiteral("/Library/Application Support/Updraft/installed")
                                           : QtText::fromStd(env.sys.home) + QStringLiteral("/.local/share/updraft/installed");
    QJsonObject rec{{"id", id}, {"name", name}, {"version", version}, {"publisher", publisher}, {"uninstall", uninstall}, {"location", env.outDir()}};
    if (!a.flagValue("modify").isEmpty()) rec.insert(QStringLiteral("modify"), a.flagValue("modify"));
    return writeJournaled(env, QStringLiteral("AddUninstallEntry"), dir + u'/' + id + QStringLiteral(".json"), QJsonDocument(rec).toJson(), 0644);
}

// ---------- uninstall replayers ----------

// mimeapps.list: put back the previous default app, unless the user has chosen another one since.
void replayMimeDefault(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    const QJsonObject m = QJsonDocument::fromJson(e.meta.toUtf8()).object();
    OpOutcome out;
    if (!setMimeDefault(env, QStringLiteral("Uninstall"), e.target, m.value(u"mime").toString(), m.value(u"previous").toString(),
                        m.value(u"ours").toString(), nullptr, &out)) {
        if (out.crash) crash = true;
        else warnings << QStringLiteral("could not restore the default app for %1: %2").arg(m.value(u"mime").toString(), out.error);
    }
}

// LaunchServices: put back the previous default app, unless another one was chosen since.
void replayLsDefault(OpEnv &raw, const InstallLogEntry &entry, QStringList &warnings, bool &crash)
{
    QtEnv env(raw);
    const QtLogEntry e(entry);
    const QJsonObject m = QJsonDocument::fromJson(e.meta.toUtf8()).object();
    const QString root = m.value(u"root").toString(), ours = m.value(u"bundle").toString(), prev = m.value(u"previous").toString();
    if (prev.isEmpty() || lsDefault(root, e.target) != ours) return;
    if (!env.record(QStringLiteral("Uninstall"), {e.target, prev}, lsUndo(root, e.target, ours))) { crash = env.crashed; return; }
    QString err;
    bool pending = false;
    if (!lsSetDefault(root, e.target, prev, &err, &pending)) { warnings << err; return; }
    env.done();
    if (pending) warnings << QStringLiteral("macOS asked to confirm giving %1 files back to %2; it changes once the user confirms").arg(e.target, prev);
}

} // namespace

void registerPlatformOps(OpRegistry &m)
{
    m.add("createshortcut", qtOp(opCreateShortcut));
    m.add("registerfileassoc", qtOp(opRegisterFileAssoc));
    m.add("adduninstallentry", qtOp(opAddUninstallEntry));

    registerLogReplayer("mime_default", qtReplayer(replayMimeDefault));
    registerLogReplayer("ls_default", qtReplayer(replayLsDefault));
}

} // namespace updraft::uds
