// Native Linux: shortcuts and RegisterFileAssoc /default against the real XDG tools (xdg-mime, update-mime-database),
// in a temporary home (HOME / XDG_CONFIG_HOME / XDG_DATA_HOME point into it), so the user's own settings are untouched.
// Not yet run: written for the CI Ubuntu runner. Skipped when xdg-mime is not installed.
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Interpreter.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft::uds;

class TstNativeLinux : public QObject {
    Q_OBJECT
    QTemporaryDir m_dir;
    QString home;

    QProcessEnvironment xdgEnv() const
    {
        QProcessEnvironment e = QProcessEnvironment::systemEnvironment();
        e.insert("HOME", home);
        e.insert("XDG_CONFIG_HOME", home + "/.config");
        e.insert("XDG_DATA_HOME", home + "/.local/share");
        e.insert("XDG_CURRENT_DESKTOP", "X-Generic");   // xdg-mime's generic code path: it reads mimeapps.list itself
        return e;
    }

    QString xdgMime(const QStringList &args) const
    {
        QProcess p;
        p.setProcessEnvironment(xdgEnv());
        p.start("xdg-mime", args);
        p.waitForFinished(30000);
        return QString::fromUtf8(p.readAllStandardOutput()).trimmed();
    }

    SystemContext system() const
    {
        SystemContext c = SystemContext::host();
        const std::string h = home.toStdString();
        c.home = h;
        c.appData = h + "/.config";
        c.localAppData = h + "/.local/share";
        c.desktop = h + "/Desktop";
        c.startMenuPrograms = h + "/.local/share/applications";
        return c;
    }

    static Program compile(const QByteArray &src)
    {
        CompileOptions o;
        o.target = *Target::parse("linux-x64");
        const auto r = compileSource("native.uds", src.toStdString(), o);
        if (!r.ok()) { qWarning() << (r.diagnostics.empty() ? QString() : QString::fromStdString(r.diagnostics.front().toString())); return {}; }
        return *r.program;
    }

private slots:
    void initTestCase()
    {
        if (QStandardPaths::findExecutable("xdg-mime").isEmpty()) QSKIP("xdg-mime (xdg-utils) is not installed");
        QVERIFY(m_dir.isValid());
        home = m_dir.path();
        // the tools below run as child processes of the ops: they must see the temporary home too
        qputenv("XDG_CONFIG_HOME", (home + "/.config").toUtf8());
        qputenv("XDG_DATA_HOME", (home + "/.local/share").toUtf8());
    }

    void menuEntryAndDefaultAppAreRealAndRestored()
    {
        // an app the user had chosen before
        QVERIFY(QDir().mkpath(home + "/.local/share/applications"));
        QFile other(home + "/.local/share/applications/other-viewer.desktop");
        QVERIFY(other.open(QIODevice::WriteOnly));
        other.write("[Desktop Entry]\nType=Application\nName=Other\nExec=true %f\nMimeType=application/x-updrafttest;\n");
        other.close();
        QVERIFY(QDir().mkpath(home + "/.config"));
        QFile list(home + "/.config/mimeapps.list");
        QVERIFY(list.open(QIODevice::WriteOnly));
        list.write("[Default Applications]\napplication/x-updrafttest=other-viewer.desktop;\n");
        list.close();
        QCOMPARE(xdgMime({"query", "default", "application/x-updrafttest"}), QStringLiteral("other-viewer.desktop"));

        const Program p = compile("Product \"updrafttest\"\nName \"Updraft Test\"\nVersion \"1.0.0\"\nSection \"s\" S /required\n"
                                  "  CreateShortcut \"$SMPROGRAMS/Updraft Test\" \"$INSTDIR/tool\" /desc \"Test\"\n"
                                  "  RegisterFileAssoc \".updrafttest\" \"$INSTDIR/tool\" /desc \"Updraft test file\" /default\n"
                                  "SectionEnd\n");
        RunOptions o;
        o.system = system();
        o.instDir = QString(home + "/app").toStdString();
        o.backupDir = QString(home + "/backup").toStdString();
        const RunResult r = Interpreter::run(p, o);
        QVERIFY2(r.ok, r.error.c_str());
        QVERIFY(QFileInfo::exists(home + "/.local/share/applications/Updraft Test.desktop"));
        QCOMPARE(xdgMime({"query", "default", "application/x-updrafttest"}), QStringLiteral("updrafttest.updrafttest.desktop"));
        // update-mime-database ran: a file with the extension is recognised as the new type
        QFile sample(home + "/sample.updrafttest");
        QVERIFY(sample.open(QIODevice::WriteOnly));
        sample.write("x");
        sample.close();
        QCOMPARE(xdgMime({"query", "filetype", home + "/sample.updrafttest"}), QStringLiteral("application/x-updrafttest"));

        o.backupDir = QString(home + "/backup2").toStdString();
        const RunResult u = Interpreter::uninstall(p, r.installLog, o);
        QVERIFY2(u.ok, u.error.c_str());
        QCOMPARE(xdgMime({"query", "default", "application/x-updrafttest"}), QStringLiteral("other-viewer.desktop"));
        QVERIFY(!QFileInfo::exists(home + "/.local/share/applications/Updraft Test.desktop"));
        QVERIFY(!QFileInfo::exists(home + "/.local/share/applications/updrafttest.updrafttest.desktop"));
    }
};

QTEST_GUILESS_MAIN(TstNativeLinux)
#include "tst_native_linux.moc"
