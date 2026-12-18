#include "updraft/uds/FsUtil.h"
#include "updraft/uds/OpApi.h"
#include "updraft/uds/Undo.h"
#include "updraft/uds/Interpreter.h"

#include <QFile>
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

    void undoKindsCanBeRegistered()
    {
        QCOMPARE(undo::apply({{"k", "no_such_kind"}}), QStringLiteral("unknown undo action 'no_such_kind'"));
        int called = 0;
        undo::registerKind("test_kind", [&](const QJsonObject &a) { ++called; return a.value("fail").toBool() ? QStringLiteral("boom") : QString(); });
        QCOMPARE(undo::apply({{"k", "test_kind"}}), QString());
        QCOMPARE(undo::apply({{"k", "test_kind"}, {"fail", true}}), QStringLiteral("boom"));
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
