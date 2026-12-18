// Native Windows registry backend. Compiled only with -DUPDRAFT_WINDOWS_SUPPORT=ON on Windows (see CMakeLists).
#include "Platform.h"

#include <QByteArray>
#include <QtCore/qt_windows.h>

namespace updraft::uds {

namespace {

bool splitKey(const QString &full, HKEY *root, QString *sub)
{
    const QString hive = full.section(u'\\', 0, 0).toUpper();
    *sub = full.section(u'\\', 1);
    if (hive == u"HKLM") *root = HKEY_LOCAL_MACHINE;
    else if (hive == u"HKCU") *root = HKEY_CURRENT_USER;
    else if (hive == u"HKCR") *root = HKEY_CLASSES_ROOT;
    else return false;
    return true;
}

std::wstring w(const QString &s) { return s.toStdWString(); }

REGSAM view() { return KEY_WOW64_64KEY; }

DWORD typeOf(const QString &t)
{
    if (t == u"expand") return REG_EXPAND_SZ;
    if (t == u"dword") return REG_DWORD;
    if (t == u"qword") return REG_QWORD;
    if (t == u"multi") return REG_MULTI_SZ;
    if (t == u"bin") return REG_BINARY;
    return REG_SZ;
}

QString nameOf(DWORD t)
{
    switch (t) {
    case REG_EXPAND_SZ: return QStringLiteral("expand");
    case REG_DWORD: return QStringLiteral("dword");
    case REG_QWORD: return QStringLiteral("qword");
    case REG_MULTI_SZ: return QStringLiteral("multi");
    case REG_BINARY: return QStringLiteral("bin");
    default: return QStringLiteral("sz");
    }
}

QString decode(DWORD type, const QByteArray &raw)
{
    switch (type) {
    case REG_DWORD: return raw.size() >= 4 ? QString::number(*reinterpret_cast<const quint32 *>(raw.constData())) : QString();
    case REG_QWORD: return raw.size() >= 8 ? QString::number(*reinterpret_cast<const quint64 *>(raw.constData())) : QString();
    case REG_BINARY: return QString::fromLatin1(raw.toBase64());
    case REG_MULTI_SZ: {
        QString s = QString::fromWCharArray(reinterpret_cast<const wchar_t *>(raw.constData()), raw.size() / 2);
        return s.left(s.size() - 1).replace(QChar(0), u'\n');
    }
    default: return QString::fromWCharArray(reinterpret_cast<const wchar_t *>(raw.constData()), raw.size() / 2).section(QChar(0), 0, 0);
    }
}

QByteArray encode(const QString &type, const QString &data)
{
    QByteArray out;
    if (type == u"dword") { const quint32 v = data.toUInt(); out.append(reinterpret_cast<const char *>(&v), 4); }
    else if (type == u"qword") { const quint64 v = data.toULongLong(); out.append(reinterpret_cast<const char *>(&v), 8); }
    else if (type == u"bin") out = QByteArray::fromBase64(data.toLatin1());
    else {
        QString s = type == u"multi" ? QString(data).replace(u'\n', QChar(0)) + QChar(0) : data;
        s.append(QChar(0));
        out.append(reinterpret_cast<const char *>(s.utf16()), int(s.size() * 2));
    }
    return out;
}

class NativeRegistry : public RegistryStore {
public:
    bool get(const QString &key, const QString &name, RegValue *out) override
    {
        HKEY root, h;
        QString sub;
        if (!splitKey(key, &root, &sub) || RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS) return false;
        DWORD type = 0, size = 0;
        bool ok = RegQueryValueExW(h, w(name).c_str(), nullptr, &type, nullptr, &size) == ERROR_SUCCESS;
        if (ok) {
            QByteArray buf(int(size), 0);
            ok = RegQueryValueExW(h, w(name).c_str(), nullptr, &type, reinterpret_cast<LPBYTE>(buf.data()), &size) == ERROR_SUCCESS;
            if (ok && out) *out = {nameOf(type), decode(type, buf)};
        }
        RegCloseKey(h);
        return ok;
    }
    bool set(const QString &key, const QString &name, const RegValue &v, QString *err) override
    {
        HKEY root, h;
        QString sub;
        if (!splitKey(key, &root, &sub) || RegCreateKeyExW(root, w(sub).c_str(), 0, nullptr, 0, KEY_SET_VALUE | view(), nullptr, &h, nullptr) != ERROR_SUCCESS) {
            if (err) *err = QStringLiteral("cannot open %1 for writing (administrator rights needed for HKLM)").arg(key);
            return false;
        }
        const QByteArray data = encode(v.type, v.data);
        const LONG rc = RegSetValueExW(h, w(name).c_str(), 0, typeOf(v.type), reinterpret_cast<const BYTE *>(data.constData()), DWORD(data.size()));
        RegCloseKey(h);
        if (rc != ERROR_SUCCESS && err) *err = QStringLiteral("cannot write %1\\%2 (error %3)").arg(key, name).arg(rc);
        return rc == ERROR_SUCCESS;
    }
    bool removeValue(const QString &key, const QString &name, QString *err) override
    {
        HKEY root, h;
        QString sub;
        if (!splitKey(key, &root, &sub) || RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_SET_VALUE | view(), &h) != ERROR_SUCCESS) return true;   // already gone
        const LONG rc = RegDeleteValueW(h, w(name).c_str());
        RegCloseKey(h);
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) { if (err) *err = QStringLiteral("cannot delete %1\\%2").arg(key, name); return false; }
        return true;
    }
    bool keyExists(const QString &key) override
    {
        HKEY root, h;
        QString sub;
        if (!splitKey(key, &root, &sub) || RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS) return false;
        RegCloseKey(h);
        return true;
    }
    RegTree snapshot(const QString &key) override
    {
        RegTree out;
        collect(key, &out);
        return out;
    }
    bool removeTree(const QString &key, QString *err) override
    {
        HKEY root;
        QString sub;
        if (!splitKey(key, &root, &sub) || sub.isEmpty()) { if (err) *err = QStringLiteral("refusing to delete %1").arg(key); return false; }
        const LONG rc = RegDeleteTreeW(root, w(sub).c_str());
        if (rc != ERROR_SUCCESS && rc != ERROR_FILE_NOT_FOUND) { if (err) *err = QStringLiteral("cannot delete key %1 (error %2)").arg(key).arg(rc); return false; }
        RegDeleteKeyW(root, w(sub).c_str());
        return true;
    }
    bool restoreTree(const RegTree &tree, QString *err) override
    {
        for (auto k = tree.cbegin(); k != tree.cend(); ++k) {
            if (k->isEmpty()) { HKEY r, h; QString s; if (splitKey(k.key(), &r, &s) && RegCreateKeyExW(r, w(s).c_str(), 0, nullptr, 0, KEY_READ | view(), nullptr, &h, nullptr) == ERROR_SUCCESS) RegCloseKey(h); }
            for (auto v = k->cbegin(); v != k->cend(); ++v)
                if (!set(k.key(), v.key(), *v, err)) return false;
        }
        return true;
    }
    bool removeKeyIfEmpty(const QString &key) override
    {
        HKEY root;
        QString sub;
        if (!splitKey(key, &root, &sub) || sub.isEmpty()) return false;
        return RegDeleteKeyW(root, w(sub).c_str()) == ERROR_SUCCESS;   // fails when it still has values/subkeys
    }

private:
    void collect(const QString &key, RegTree *out)
    {
        HKEY root, h;
        QString sub;
        if (!splitKey(key, &root, &sub) || RegOpenKeyExW(root, w(sub).c_str(), 0, KEY_READ | view(), &h) != ERROR_SUCCESS) return;
        auto &vals = (*out)[key.toLower()];
        wchar_t name[16384];
        for (DWORD i = 0;; ++i) {
            DWORD nl = 16384, type = 0, size = 0;
            if (RegEnumValueW(h, i, name, &nl, nullptr, &type, nullptr, &size) != ERROR_SUCCESS) break;
            RegValue v;
            if (get(key, QString::fromWCharArray(name, int(nl)), &v)) vals[QString::fromWCharArray(name, int(nl)).toLower()] = v;
        }
        QStringList subs;
        for (DWORD i = 0;; ++i) {
            DWORD nl = 16384;
            if (RegEnumKeyExW(h, i, name, &nl, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            subs << QString::fromWCharArray(name, int(nl));
        }
        RegCloseKey(h);
        for (const QString &s : subs) collect(key + u'\\' + s, out);
    }
};

} // namespace

std::unique_ptr<RegistryStore> openNativeRegistry(QString *)
{
    return std::make_unique<NativeRegistry>();
}

} // namespace updraft::uds
