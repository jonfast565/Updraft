#include "updraft/core/QtJson.h"
#include "updraft/uds/Compiler.h"

#include "../support/TestUtil.h"
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRandomGenerator>
#include "Test.h"
#include <QtCore>

using namespace updraft::uds;

using updraft::test::readAll;
namespace {
const QString kData = QStringLiteral(UDS_TEST_DATA_DIR);

// Absolute paths and host-dependent file modes must not leak into goldens.
QJsonValue normalize(const QJsonValue &v)
{
    if (v.isArray()) {
        QJsonArray a;
        for (const auto &x : v.toArray()) a.append(normalize(x));
        return a;
    }
    if (v.isObject()) {
        QJsonObject o;
        const QJsonObject in = v.toObject();
        for (auto it = in.begin(); it != in.end(); ++it) {
            if (it.key() == u"mode") continue;
            o[it.key()] = normalize(it.value());
        }
        return o;
    }
    return v;
}

QString baseName(QString s)
{
    return s.replace(kData + u'/', QString());
}

void checkGolden(const QString &name, const QByteArray &actual)
{
    const QString path = kData + "/golden/" + name;
    if (qEnvironmentVariableIsSet("UPDATE_GOLDENS")) {
        QFile f(path);
        REQUIRE(f.open(QIODevice::WriteOnly | QIODevice::Truncate));
        f.write(actual);
        return;
    }
    const QByteArray expected = readAll(path);
    REQUIRE_MESSAGE(!expected.isEmpty(), qPrintable("missing golden " + path + " (run with UPDATE_GOLDENS=1)"));
    UPDRAFT_COMPARE(QString::fromUtf8(actual), QString::fromUtf8(expected));
}
} // namespace

class TstUdsGolden : public QObject {
public:
    void basicScriptCompilesForEveryTarget_data()
    {
        ::updraft::test::Rows::column("target");
        for (const char *t : {"windows-x64", "macos-arm64", "linux-x64"}) ::updraft::test::Rows::newRow(t) << static_cast<QString>(QString::fromLatin1(t));
    }
    void basicScriptCompilesForEveryTarget()
    {
        UPDRAFT_FETCH(QString, target);
        CompileOptions o;
        o.target = *Target::parse(target.toStdString());
        o.payloadDir = updraft::test::u8(kData + "/golden/payload");
        const auto r = compileFile(updraft::test::u8(kData + "/golden/basic.uds"), o);
        QString msgs;
        for (const auto &d : r.diagnostics) msgs += QString::fromStdString(d.toString()) + '\n';
        REQUIRE_MESSAGE(r.ok(), qPrintable(msgs));
        QJsonObject j = updraft::QtJson::toQt(r.program->toJson()).toObject();
        QJsonArray src;
        for (const auto &s : j["sources"].toArray()) src.append(baseName(s.toString()));
        j["sources"] = src;
        const QByteArray text = QJsonDocument(normalize(j).toObject()).toJson(QJsonDocument::Indented);
        checkGolden("basic." + target + ".json", text);
    }

    void errorScript()
    {
        CompileOptions o;
        o.target = *Target::parse("linux-x64");
        const auto r = compileFile(updraft::test::u8(kData + "/golden/errors.uds"), o);
        REQUIRE(!r.ok());
        QString text;
        for (const auto &d : r.diagnostics) text += baseName(QString::fromStdString(d.toString())) + '\n';
        checkGolden("errors.linux-x64.err", text.toUtf8());
    }

    void compilingIsDeterministic()
    {
        CompileOptions o;
        o.target = *Target::parse("macos-arm64");
        o.payloadDir = updraft::test::u8(kData + "/golden/payload");
        const auto a = compileFile(updraft::test::u8(kData + "/golden/basic.uds"), o);
        const auto b = compileFile(updraft::test::u8(kData + "/golden/basic.uds"), o);
        UPDRAFT_COMPARE(a.program->dump(), b.program->dump());
    }

    // Truncated and corrupted input must yield diagnostics, never a crash or a hang.
    void truncatedInputNeverCrashes()
    {
        const QByteArray src = readAll(kData + "/golden/basic.uds") + readAll(kData + "/golden/errors.uds");
        CompileOptions o;
        for (int cut = 0; cut <= src.size(); ++cut) {
            const auto r = compileSource("fuzz.uds", src.left(cut), o);
            REQUIRE_MESSAGE((r.ok() || !r.diagnostics.empty()), qPrintable(QString("cut %1").arg(cut)));
        }
    }

    void mutatedInputNeverCrashes()
    {
        const QByteArray base = readAll(kData + "/golden/basic.uds");
        QRandomGenerator rng(1234);
        CompileOptions o;
        for (int iter = 0; iter < 1500; ++iter) {
            QByteArray s = base;
            const int edits = 1 + int(rng.bounded(6u));
            for (int e = 0; e < edits && !s.isEmpty(); ++e) {
                const int pos = int(rng.bounded(quint32(s.size())));
                switch (rng.bounded(4u)) {
                case 0: s[pos] = char(rng.bounded(256u)); break;
                case 1: s.insert(pos, char(rng.bounded(256u))); break;
                case 2: s.remove(pos, 1 + int(rng.bounded(8u))); break;
                default: s.insert(pos, QByteArray("\"$\\${!;/*\n").mid(int(rng.bounded(10u)), 1 + int(rng.bounded(3u)))); break;
                }
            }
            const auto r = compileSource("fuzz.uds", s, o);
            REQUIRE_MESSAGE((r.ok() || !r.diagnostics.empty()), qPrintable(QString("iteration %1").arg(iter)));
        }
    }

    void randomBinaryNeverCrashes()
    {
        QRandomGenerator rng(99);
        CompileOptions o;
        for (int iter = 0; iter < 300; ++iter) {
            QByteArray s(int(rng.bounded(400u)), Qt::Uninitialized);
            for (char &c : s) c = char(rng.bounded(256u));
            (void)compileSource("bin.uds", s, o);
        }
    }

    void hostileSizes()
    {
        CompileOptions o;
        // very long line
        REQUIRE(!compileSource("x.uds", "Name \"" + QByteArray(100000, 'a') + "\"\n", o).ok());
        // deep nesting of blocks
        QByteArray deep = "Function f\n";
        for (int i = 0; i < 200; ++i) deep += "${If} $0 == 1\n";
        REQUIRE(!compileSource("x.uds", deep, o).ok());
        // macro bomb: each level doubles
        QByteArray bomb = "!macro M0\nDetailPrint \"x\"\n!macroend\n";
        for (int i = 1; i < 30; ++i)
            bomb += "!macro M" + QByteArray::number(i) + "\n!insertmacro M" + QByteArray::number(i - 1) + "\n!insertmacro M" + QByteArray::number(i - 1) + "\n!macroend\n";
        bomb += "Function f\n!insertmacro M29\nFunctionEnd\n";
        const auto r = compileSource("x.uds", bomb, o);
        REQUIRE(!r.ok()); // capped, not exponential time/memory
    }
};

UPDRAFT_DATA_CASE(TstUdsGolden, basicScriptCompilesForEveryTarget)
UPDRAFT_CASE(TstUdsGolden, errorScript)
UPDRAFT_CASE(TstUdsGolden, compilingIsDeterministic)
UPDRAFT_CASE(TstUdsGolden, truncatedInputNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, mutatedInputNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, randomBinaryNeverCrashes)
UPDRAFT_CASE(TstUdsGolden, hostileSizes)
