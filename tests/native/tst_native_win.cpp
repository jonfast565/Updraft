// Native Windows: a Start Menu shortcut and a file association written by the real backends (IShellLink, registry),
// read back through the Windows APIs, then uninstalled. Per-user only (HKCU, this user's Start Menu), with a made-up
// extension, and everything is removed at the end. Built only with UPDRAFT_WINDOWS_SUPPORT=ON.
// Not yet compiled or run: written for the GitHub Actions Windows runner.
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include <QDir>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QTest>
#include <QUuid>

#include <QtCore/qt_windows.h>
#include <shlobj.h>
#include <shlwapi.h>

using namespace updraft::uds;

namespace {

QString regString(HKEY root, const QString &key, const QString &name, bool *found = nullptr)
{
    wchar_t buf[1024];
    DWORD size = sizeof(buf);
    const LSTATUS s = RegGetValueW(root, reinterpret_cast<LPCWSTR>(key.utf16()), name.isEmpty() ? nullptr : reinterpret_cast<LPCWSTR>(name.utf16()),
                                   RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_NOEXPAND, nullptr, buf, &size);
    if (found) *found = s == ERROR_SUCCESS;
    return s == ERROR_SUCCESS ? QString::fromWCharArray(buf) : QString();
}

bool regKeyExists(HKEY root, const QString &key)
{
    HKEY h = nullptr;
    const bool ok = RegOpenKeyExW(root, reinterpret_cast<LPCWSTR>(key.utf16()), 0, KEY_READ, &h) == ERROR_SUCCESS;
    if (h) RegCloseKey(h);
    return ok;
}

struct Link { QString target, args, icon; };

bool readShortcut(const QString &lnk, Link *out)
{
    IShellLinkW *link = nullptr;
    IPersistFile *file = nullptr;
    bool ok = false;
    if (SUCCEEDED(CoCreateInstance(CLSID_ShellLink, nullptr, CLSCTX_INPROC_SERVER, IID_IShellLinkW, reinterpret_cast<void **>(&link)))) {
        if (SUCCEEDED(link->QueryInterface(IID_IPersistFile, reinterpret_cast<void **>(&file)))) {
            if (SUCCEEDED(file->Load(reinterpret_cast<LPCOLESTR>(QDir::toNativeSeparators(lnk).utf16()), STGM_READ))) {
                wchar_t buf[MAX_PATH * 2];
                int iconIndex = 0;
                if (SUCCEEDED(link->GetPath(buf, MAX_PATH * 2, nullptr, SLGP_RAWPATH))) out->target = QString::fromWCharArray(buf);
                if (SUCCEEDED(link->GetArguments(buf, MAX_PATH * 2))) out->args = QString::fromWCharArray(buf);
                if (SUCCEEDED(link->GetIconLocation(buf, MAX_PATH * 2, &iconIndex))) out->icon = QString::fromWCharArray(buf);
                ok = true;
            }
            file->Release();
        }
        link->Release();
    }
    return ok;
}

QString assocString(ASSOCSTR what, const QString &ext)
{
    wchar_t buf[1024];
    DWORD size = 1024;
    const HRESULT hr = AssocQueryStringW(ASSOCF_NONE, what, reinterpret_cast<LPCWSTR>(ext.utf16()), L"open", buf, &size);
    return SUCCEEDED(hr) ? QString::fromWCharArray(buf) : QString();
}

} // namespace

class TstNativeWin : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString tag, ext, product;

private slots:
    void initTestCase()
    {
        QVERIFY(m_dir.isValid());
        QVERIFY(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)));
        tag = QUuid::createUuid().toString(QUuid::Id128).left(8);
        ext = ".updrafttest" + tag.left(4);       // made up, so no real program's association is touched
        product = "UpdraftNative" + tag;
    }

    void shortcutAndAssociationRoundTrip()
    {
        const QString inst = QDir::toNativeSeparators(m_dir.filePath("app"));
        // (named placeholders: QString::arg would also replace the %1 that Windows substitutes with the file)
        const QByteArray src = QStringLiteral(
            "Product \"PRODUCT\"\nName \"Updraft Native Test\"\nVersion \"1.0.0\"\nRequestExecutionLevel user\n"
            "Section \"s\" S /required\n"
            "  CreateShortcut \"$SMPROGRAMS\\PRODUCT\\Updraft Native Test.lnk\" \"$INSTDIR\\tool.exe\" \"--open\" /icon \"$INSTDIR\\tool.exe\" /desc \"Native test\"\n"
            "  RegisterFileAssoc \"EXT\" '\"$INSTDIR\\tool.exe\" \"%1\"' /desc \"Updraft test document\" /default\n"
            "SectionEnd\n").replace("PRODUCT", product).replace("EXT", ext).toUtf8();
        CompileOptions co;
        co.target = *Target::parse("windows-x64");
        const auto c = compileSource("native.uds", src.toStdString(), co);
        QVERIFY2(c.ok(), qPrintable((c.diagnostics.empty() ? QString() : QString::fromStdString(c.diagnostics.front().toString()))));
        RunOptions o;
        o.system = SystemContext::host();
        o.instDir = QString(inst).toStdString();
        o.backupDir = QString(m_dir.filePath("backup")).toStdString();
        o.allowForeignTarget = true;   // an arm64 runner runs the x64-targeted script the same way
        const RunResult r = Interpreter::run(*c.program, o);
        QVERIFY2(r.ok, r.error.c_str());

        // the shortcut is a real .lnk in this user's Start Menu, in its own folder
        const QString folder = QString::fromStdString(o.system.startMenuPrograms) + "/" + product;
        const QString lnk = folder + "/Updraft Native Test.lnk";
        QVERIFY(QFileInfo::exists(lnk));
        Link l;
        QVERIFY(readShortcut(lnk, &l));
        QCOMPARE(QDir::fromNativeSeparators(l.target).toLower(), QDir::fromNativeSeparators(inst + "\\tool.exe").toLower());
        QCOMPARE(l.args, QStringLiteral("--open"));
        QVERIFY(QDir::fromNativeSeparators(l.icon).endsWith("tool.exe", Qt::CaseInsensitive));

        // Windows resolves the extension to our ProgId and command; "Open with" and Default Apps list it
        const QString progId = product + "." + ext.mid(1);
        QCOMPARE(assocString(ASSOCSTR_PROGID, ext), progId);
        QVERIFY2(assocString(ASSOCSTR_COMMAND, ext).contains("tool.exe", Qt::CaseInsensitive), qPrintable(assocString(ASSOCSTR_COMMAND, ext)));
        bool found = false;
        regString(HKEY_CURRENT_USER, "Software\\Classes\\" + ext + "\\OpenWithProgids", progId, &found);
        QVERIFY(found);
        QCOMPARE(regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test"), "Software\\" + product + "\\Capabilities");
        QCOMPARE(regString(HKEY_CURRENT_USER, "Software\\" + product + "\\Capabilities\\FileAssociations", ext), progId);
        QVERIFY((r.followUps == std::vector<std::string>{"default-apps ms-settings:defaultapps?registeredAppUser=Updraft%20Native%20Test"}));

        // uninstall leaves nothing behind
        o.backupDir = QString(m_dir.filePath("backup2")).toStdString();
        const RunResult u = Interpreter::uninstall(*c.program, r.installLog, o);
        QVERIFY2(u.ok, u.error.c_str());
        QVERIFY(!QFileInfo::exists(lnk));
        QVERIFY(!QFileInfo::exists(folder));
        QVERIFY(!regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + ext));
        QVERIFY(!regKeyExists(HKEY_CURRENT_USER, "Software\\Classes\\" + progId));
        QVERIFY(!regKeyExists(HKEY_CURRENT_USER, "Software\\" + product));
        regString(HKEY_CURRENT_USER, "Software\\RegisteredApplications", "Updraft Native Test", &found);
        QVERIFY(!found);
    }

    void cleanupTestCase() { CoUninitialize(); }
};

QTEST_GUILESS_MAIN(TstNativeWin)
#include "tst_native_win.moc"
