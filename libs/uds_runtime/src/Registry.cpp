#include "updraft/uds/Registry.h"
#include "Platform.h"
#include "updraft/uds/FsUtil.h"
#include "updraft/core/QtJson.h"

#include <QFileInfo>

#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QSaveFile>

namespace updraft::uds {

QString makeRegKey(const QString &hiveIn, const QString &subkey)
{
    const QString hive = hiveIn.toUpper();
    static const QStringList ok{"HKLM", "HKCU", "HKCR"};
    if (!ok.contains(hive)) return {};
    QString sub = subkey;
    sub.replace(u'/', u'\\');
    while (sub.startsWith(u'\\')) sub.remove(0, 1);
    while (sub.endsWith(u'\\')) sub.chop(1);
    if (sub.contains(u'\n') || sub.contains(u'\0') || sub.contains(u"\\\\")) return {};
    return sub.isEmpty() ? hive : hive + u'\\' + sub;
}

namespace {

class FileRegistry : public RegistryStore {
public:
    explicit FileRegistry(QString root) : m_path(root + QStringLiteral("/registry.json")) { load(); }

    bool get(const QString &key, const QString &name, RegValue *out) override
    {
        const auto k = m_tree.constFind(key.toLower());
        if (k == m_tree.cend()) return false;
        const auto v = k->constFind(name.toLower());
        if (v == k->cend()) return false;
        if (out) *out = *v;
        return true;
    }
    bool set(const QString &key, const QString &name, const RegValue &v, QString *err) override
    {
        m_tree[key.toLower()][name.toLower()] = v;
        return save(err);
    }
    bool removeValue(const QString &key, const QString &name, QString *err) override
    {
        const auto k = m_tree.find(key.toLower());
        if (k != m_tree.end()) k->remove(name.toLower());
        return save(err);
    }
    bool keyExists(const QString &key) override
    {
        const QString p = key.toLower();
        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
            if (it.key() == p || it.key().startsWith(p + u'\\')) return true;
        return false;
    }
    RegTree snapshot(const QString &key) override
    {
        RegTree out;
        const QString p = key.toLower();
        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
            if (it.key() == p || it.key().startsWith(p + u'\\')) out.insert(it.key(), it.value());
        return out;
    }
    bool removeTree(const QString &key, QString *err) override
    {
        const QString p = key.toLower();
        for (auto it = m_tree.begin(); it != m_tree.end();) {
            if (it.key() == p || it.key().startsWith(p + u'\\')) it = m_tree.erase(it); else ++it;
        }
        return save(err);
    }
    bool restoreTree(const RegTree &tree, QString *err) override
    {
        for (auto it = tree.cbegin(); it != tree.cend(); ++it) m_tree[it.key()] = it.value();
        return save(err);
    }
    bool removeKeyIfEmpty(const QString &key) override
    {
        const QString p = key.toLower();
        for (auto it = m_tree.cbegin(); it != m_tree.cend(); ++it)
            if (it.key().startsWith(p + u'\\') || (it.key() == p && !it->isEmpty())) return false;
        m_tree.remove(p);
        return save(nullptr);
    }

private:
    void load()
    {
        QFile f(m_path);
        if (!f.open(QIODevice::ReadOnly)) return;
        const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
        for (auto k = o.begin(); k != o.end(); ++k) {
            const QJsonObject vals = k->toObject();
            for (auto v = vals.begin(); v != vals.end(); ++v)
                m_tree[k.key()][v.key()] = {v->toObject().value("t").toString(), v->toObject().value("v").toString()};
            if (vals.isEmpty()) m_tree[k.key()];
        }
    }
    bool save(QString *err)
    {
        QJsonObject o;
        for (auto k = m_tree.cbegin(); k != m_tree.cend(); ++k) {
            QJsonObject vals;
            for (auto v = k->cbegin(); v != k->cend(); ++v) vals[v.key()] = QJsonObject{{"t", v->type}, {"v", v->data}};
            o[k.key()] = vals;
        }
        QDir().mkpath(QFileInfo(m_path).absolutePath());
        QSaveFile f(m_path);
        if (!f.open(QIODevice::WriteOnly) ) { if (err) *err = f.errorString(); return false; }
        f.write(QJsonDocument(o).toJson());
        if (!f.commit()) { if (err) *err = f.errorString(); return false; }
        return true;
    }

    QString m_path;
    RegTree m_tree;
};

QJsonObject treeToJson(const RegTree &t)
{
    QJsonObject o;
    for (auto k = t.cbegin(); k != t.cend(); ++k) {
        QJsonObject vals;
        for (auto v = k->cbegin(); v != k->cend(); ++v) vals[v.key()] = QJsonObject{{"t", v->type}, {"v", v->data}};
        o[k.key()] = vals;
    }
    return o;
}

RegTree treeFromJson(const QJsonObject &o)
{
    RegTree t;
    for (auto k = o.begin(); k != o.end(); ++k) {
        t[k.key()];
        const QJsonObject vals = k->toObject();
        for (auto v = vals.begin(); v != vals.end(); ++v)
            t[k.key()][v.key()] = {v->toObject().value("t").toString(), v->toObject().value("v").toString()};
    }
    return t;
}

} // namespace

#if !(defined(UPDRAFT_WINDOWS_SUPPORT) && defined(Q_OS_WIN))
std::unique_ptr<RegistryStore> openNativeRegistry(QString *err)
{
    if (err) *err = QStringLiteral("the Windows registry is not available on this platform");
    return nullptr;
}
#else
std::unique_ptr<RegistryStore> openNativeRegistry(QString *err);   // RegistryWin.cpp
#endif

std::unique_ptr<RegistryStore> openRegistry(const QString &sysRoot, QString *err)
{
    if (!sysRoot.isEmpty()) return std::make_unique<FileRegistry>(sysRoot);
    return openNativeRegistry(err);
}

QJsonObject regValueUndo(const QString &root, const QString &key, const QString &name, const RegValue *old, bool keyExisted)
{
    return {{"k", "reg_value"}, {"root", root}, {"key", key}, {"name", name}, {"had", old != nullptr},
            {"type", old ? old->type : QString()}, {"data", old ? old->data : QString()}, {"keyExisted", keyExisted}};
}

QJsonObject regTreeUndo(const QString &root, const RegTree &tree) { return {{"k", "reg_tree"}, {"root", root}, {"tree", treeToJson(tree)}}; }

static QString applyPlatformUndoQt(const QJsonObject &a, bool *handled);

std::string applyPlatformUndo(const base::Json &action, bool *handled)
{
    return applyPlatformUndoQt(QtJson::toQt(action).toObject(), handled).toStdString();
}

QString applyPlatformUndoQt(const QJsonObject &a, bool *handled)
{
    *handled = true;
    const QString k = a.value(u"k").toString();
    QString err;
    if (k == u"reg_value" || k == u"reg_tree") {
        const auto reg = openRegistry(a.value(u"root").toString(), &err);
        if (!reg) return err;
        if (k == u"reg_tree") return reg->restoreTree(treeFromJson(a.value(u"tree").toObject()), &err) ? QString() : err;
        const QString key = a.value(u"key").toString(), name = a.value(u"name").toString();
        if (a.value(u"had").toBool()) return reg->set(key, name, {a.value(u"type").toString(), a.value(u"data").toString()}, &err) ? QString() : err;
        if (!reg->removeValue(key, name, &err)) return err;
        if (!a.value(u"keyExisted").toBool()) reg->removeKeyIfEmpty(key);
        return {};
    }
    if (k == u"service_remove") return applyServiceRemove(a);
    if (k == u"os_cmd") return applyOsCommands(a);
    if (k == u"ls_default") return launchservices::applyUndo(a);
    *handled = false;
    return {};
}

} // namespace updraft::uds
