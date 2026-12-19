#include "../support/TestUtil.h"
#include "updraft/uds/Files.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds/Interpreter.h"
#include "updraft/uds/Registry.h"

#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QTemporaryDir>
#include <QTest>

using namespace updraft;
using namespace updraft::uds;

// The runtime is open for extension: new ops, undo kinds, env backends and uninstall replayers register
// themselves; none of these tests touch engine code.
class TstUdsExtend : public QObject {
    Q_OBJECT
private slots:
    void platformUndoKinds()
    {
        using updraft::base::Json;
        QTemporaryDir dir;
        const std::string root = dir.path().toStdString();
#ifndef _WIN32
        // os_cmd: every command runs; the failures are reported together
        Json cmds = Json::Array{};
        cmds.push(Json(Json::Array{"/usr/bin/true"}));
        cmds.push(Json(Json::Array{"/usr/bin/false"}));
        cmds.push(Json(Json::Array{"/bin/sh", "-c", "touch '" + root + "/ran'"}));
        const std::string why = Undo::apply(Json().set("k", "os_cmd").set("cmds", cmds));
        QVERIFY2(why.find("/usr/bin/false") != std::string::npos, why.c_str());
        QVERIFY(QFile::exists(dir.filePath("ran")));
#endif
        // ls_default in a sandbox: the stand-in gets the previous app back, keyed by the lower-cased extension
        QCOMPARE(Undo::apply(Json().set("k", "ls_default").set("root", root).set("ext", ".ÄCME").set("bundle", "com.example.viewer")), std::string());
        const auto ls = Json::parse(updraft::test::readAll(dir.filePath("launchservices.json")).toStdString());
        QVERIFY(ls);
        QCOMPARE((*ls)["defaults"][".äcme"].asString(), std::string("com.example.viewer"));
        // a damaged stand-in is refused and left as it is
        QVERIFY(updraft::test::writeFile(dir.filePath("launchservices.json"), "{oops"));
        QVERIFY(!Undo::apply(Json().set("k", "ls_default").set("root", root).set("ext", ".x").set("bundle", "b")).empty());
        QCOMPARE(updraft::test::readAll(dir.filePath("launchservices.json")), QByteArray("{oops"));
        // service_remove in a sandbox deletes the service's registry tree
        std::string err;
        QVERIFY(Registry::open(root, &err)->set("HKLM\\SYSTEM\\CurrentControlSet\\Services\\Acme", "Start", {"dword", "2"}, &err));
        QCOMPARE(Undo::apply(Json().set("k", "service_remove").set("root", root).set("name", "Acme")), std::string());
        QVERIFY(!Registry::open(root, &err)->keyExists("HKLM\\SYSTEM\\CurrentControlSet\\Services\\Acme"));
    }

    void durableCopyWritesTheBytesAndReportsMissingFiles()
    {
        QTemporaryDir d;
        QVERIFY(d.isValid());
        QFile src(d.path() + "/src.bin");
        QVERIFY(src.open(QIODevice::WriteOnly));
        src.write("payload");
        src.close();
        const std::string dir = d.path().toStdString();
        std::string err;
        QVERIFY2(uds::Files::copyFileDurable(dir + "/src.bin", dir + "/sub/dst.bin", &err), err.c_str());
        QFile dst(d.path() + "/sub/dst.bin");
        QVERIFY(dst.open(QIODevice::ReadOnly));
        QCOMPARE(dst.readAll(), QByteArray("payload"));
        QVERIFY(uds::Files::syncFile(dir + "/src.bin", &err));
        QVERIFY(!uds::Files::syncFile(dir + "/missing", &err));
        QVERIFY(!uds::Files::copyFileDurable(dir + "/missing", dir + "/x", &err));
    }

    void builtinRegistryCoversEveryDeclaredOp()
    {
        QVERIFY2(Interpreter::missingImplementations().empty(), qPrintable(updraft::test::q(Interpreter::missingImplementations()).join(",")));
    }

    void registryIsCaseInsensitiveAndExtensible()
    {
        OpRegistry r = OpRegistry::builtin();
        QVERIFY(r.find("DetailPrint"));
        QVERIFY(!r.find("RegWriteFoo"));
        r.addModule([](OpRegistry &reg) { reg.add("RegWriteFoo", [](OpEnv &, const OpArgs &) { return OpOutcome{}; }); });
        QVERIFY(r.find("regwritefoo"));
        QVERIFY(!OpRegistry::shared().find("RegWriteFoo"));   // extending a copy leaves the shared default untouched
        { const auto n = r.names(); QVERIFY(std::find(n.begin(), n.end(), "detailprint") != n.end()); }
    }

    // Journal rows keep the bytes the Qt writer gave them, so rows from either build read back the same.
    void undoRowsMatchTheQtWriter()
    {
        const QString odd = QString::fromUtf8("/tmp/a \"q\" \\b\t\x01\x1f/\u00e9\u2028\xf0\x9f\x98\x80/\x7f</x>");
        const std::string s = odd.toStdString();
        const Undo::List mine{Undo::removeFile(s), Undo::removeDir(s), Undo::restoreFile(s, s + ".bak", 0755), Undo::restoreMove(s, "/x"),
                              Undo::chmod(s, 0), Undo::restoreSymlink(s, "../t"), Undo::makeDir(s, -1)};
        const QJsonArray qt{QJsonObject{{"k", "remove_file"}, {"path", odd}}, QJsonObject{{"k", "remove_dir"}, {"path", odd}},
                            QJsonObject{{"k", "restore_file"}, {"path", odd}, {"backup", odd + ".bak"}, {"mode", 0755}},
                            QJsonObject{{"k", "restore_move"}, {"from", odd}, {"to", "/x"}}, QJsonObject{{"k", "chmod"}, {"path", odd}, {"mode", 0}},
                            QJsonObject{{"k", "restore_symlink"}, {"path", odd}, {"target", "../t"}},
                            QJsonObject{{"k", "make_dir"}, {"path", odd}, {"mode", -1}}};
        const QByteArray want = QJsonDocument(qt).toJson(QJsonDocument::Compact);
        QCOMPARE(QByteArray::fromStdString(base::Json(mine).dump()), want);
        const auto back = base::Json::parse(want.toStdString());
        QVERIFY(back);
        QCOMPARE(back->array(), mine);
    }

    void undoKindsCanBeRegistered()
    {
        QCOMPARE(Undo::apply(base::Json().set("k", "no_such_kind")), std::string("unknown undo action 'no_such_kind'"));
        int called = 0;
        Undo::registerKind("test_kind", [&](const base::Json &a) { ++called; return a["fail"].asBool() ? std::string("boom") : std::string(); });
        QCOMPARE(Undo::apply(base::Json().set("k", "test_kind")), std::string());
        QCOMPARE(Undo::apply(base::Json().set("k", "test_kind").set("fail", true)), std::string("boom"));
        QCOMPARE(called, 2);
    }

    void envBackendsArePluggable()
    {
        QVERIFY(makeEnvBackend("linux"));
        QVERIFY(makeEnvBackend("macos"));
        QVERIFY(!makeEnvBackend("plan9"));
        struct Fake : EnvBackend {
            bool changePath(OpEnv &, const std::string &, const std::string &, const std::string &, std::string *) override { return true; }
            bool changeVar(OpEnv &, bool, const std::string &, const std::string &, const std::string &, std::string *) override { return true; }
        };
        registerEnvBackend("plan9", [] { return std::make_unique<Fake>(); });
        QVERIFY(makeEnvBackend("plan9"));
    }
};

QTEST_APPLESS_MAIN(TstUdsExtend)
#include "tst_uds_extend.moc"
