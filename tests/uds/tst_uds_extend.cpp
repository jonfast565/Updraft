#include "updraft/uds/FsUtil.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds/Interpreter.h"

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
    void durableCopyWritesTheBytesAndReportsMissingFiles()
    {
        QTemporaryDir d;
        QVERIFY(d.isValid());
        QFile src(d.path() + "/src.bin");
        QVERIFY(src.open(QIODevice::WriteOnly));
        src.write("payload");
        src.close();
        QString err;
        QVERIFY2(uds::fsu::copyFileDurable(d.path() + "/src.bin", d.path() + "/sub/dst.bin", &err), qPrintable(err));
        QFile dst(d.path() + "/sub/dst.bin");
        QVERIFY(dst.open(QIODevice::ReadOnly));
        QCOMPARE(dst.readAll(), QByteArray("payload"));
        QVERIFY(uds::fsu::syncFile(d.path() + "/src.bin", &err));
        QVERIFY(!uds::fsu::syncFile(d.path() + "/missing", &err));
        QVERIFY(!uds::fsu::copyFileDurable(d.path() + "/missing", d.path() + "/x", &err));
    }

    void builtinRegistryCoversEveryDeclaredOp()
    {
        QVERIFY2(Interpreter::missingImplementations().isEmpty(), qPrintable(Interpreter::missingImplementations().join(",")));
    }

    void registryIsCaseInsensitiveAndExtensible()
    {
        OpRegistry r = OpRegistry::builtin();
        QVERIFY(r.find("DetailPrint"));
        QVERIFY(!r.find("RegWriteFoo"));
        r.addModule([](OpRegistry &reg) { reg.add("RegWriteFoo", [](OpEnv &, const OpArgs &) { return OpOutcome{}; }); });
        QVERIFY(r.find("regwritefoo"));
        QVERIFY(!OpRegistry::shared().find("RegWriteFoo"));   // extending a copy leaves the shared default untouched
        QVERIFY(r.names().contains("detailprint"));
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
            bool changePath(OpEnv &, const QString &, const QString &, const QString &, QString *) override { return true; }
            bool changeVar(OpEnv &, bool, const QString &, const QString &, const QString &, QString *) override { return true; }
        };
        registerEnvBackend("plan9", [] { return std::make_unique<Fake>(); });
        QVERIFY(makeEnvBackend("plan9"));
    }
};

QTEST_APPLESS_MAIN(TstUdsExtend)
#include "tst_uds_extend.moc"
