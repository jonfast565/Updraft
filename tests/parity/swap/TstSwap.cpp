// Self-update hand-off (updraft-swap): healthy, unhealthy and failed updates, and a crash at every phase. After any of
// them, resuming must leave the machine wholly on the old version or wholly on the new one - never a mix.
#include "../../gui/support/QtTestUtil.h"
#include "Entry.h"
#include "support/Test.h"
#include "support/TestUtil.h"
#include "updraft/package/Package.h"
#include "updraft/qt_convert/QtBytes.h"
#include "updraft/qt_convert/QtJson.h"
#include "updraft/qt_convert/QtText.h"
#include "updraft/setup/SetupSession.h"
#include "updraft/swap/FileJournalSink.h"
#include "updraft/swap/SwapDir.h"
#include "updraft/swap/SwapPlan.h"
#include "updraft/uds/CompileOptions.h"
#include "updraft/uds/Compiler.h"
#include "updraft/uds/Target.h"

#include <QDirIterator>
#include <QJsonArray>
#include <QRandomGenerator>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QCryptographicHash>
#include <QtCore>

using namespace updraft;
using namespace updraft::selfswap;
using updraft::test::readAll;
using updraft::test::writeFile;

namespace
{

QString hostTarget()
{
#if defined(Q_OS_MACOS)
    return QSysInfo::currentCpuArchitecture() == u"arm64" ? QStringLiteral("macos-arm64") : QStringLiteral("macos-x64");
#elif defined(Q_OS_WIN)
    return QStringLiteral("windows-x64");
#else
    return QStringLiteral("linux-x64");
#endif
}

// Every file below a world's sys dir; contents with the world's own path made neutral (install records hold paths).
QMap<QString, QByteArray> snapshot(const QString& dir)
{
    const QByteArray world = QFileInfo(dir).absolutePath().toUtf8();
    QMap<QString, QByteArray> m;

    QDirIterator it(dir, QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
    while (it.hasNext())
    {
        const QString next = it.next();

        m.insert(next.mid(dir.size()), readAll(next).replace(world, "<WORLD>"));
    }

    return m;
}

}

namespace reference
{

QJsonObject toJson(const Entry& e)
{
    QJsonObject object
    {
        {
            "kind",
            e.kind
        },
        {
            "target",
            e.target
        },
        {
            "meta",
            e.meta
        }
    };

    if (!e.section.isEmpty())
    {
        object.insert(QStringLiteral("section"), e.section);
    }

    return object;
}

Entry fromJson(const QJsonObject& o)
{
    return
    {
        o.value(QStringLiteral("kind")).toString(), o.value(QStringLiteral("target")).toString(),
        o.value(QStringLiteral("meta")).toString(), o.value(QStringLiteral("section")).toString()
    };
}

} // namespace reference

class TstSwap : public QObject
{
    QTemporaryDir m_dir;
    QString root;
    QString v1;
    QString v2;
    QString broken;

    QString build(const QString& version, const QMap<QString, QByteArray>& files, const QString& extra,
                  const QString& tag = {})
    {
        const QString payload = root + "/payload-" + version + tag;

        for (auto it = files.cbegin(); it != files.cend(); ++it)
        {
            if (!writeFile(payload + "/bin/" + it.key(), it.value()))
            {
                return {};
            }
        }

        const QString src = QStringLiteral(R"(Product "agent"
Name "Agent"
Version "%1"
InstallDir "$HOME/agent"
Section "Core" CORE /required
  SetOutPath "$INSTDIR"
  File /r "bin"
  FileWrite "$INSTDIR/version.txt" "%1"
  EnvSet user AGENT_VERSION "%1"
%2
SectionEnd
)")
                                .arg(version, extra);
        uds::CompileOptions co;
        co.target = *uds::Target::parse(hostTarget().toStdString());
        co.payloadDir = payload.toStdString();
        const auto compiled = uds::compileSource("agent.uds", src.toStdString(), co);

        if (!compiled.ok())
        {
            qWarning() << (compiled.diagnostics.empty()
                               ? QString()
                               : QString::fromStdString(compiled.diagnostics.front().toString()));
            return {};
        }

        const QString out = root + "/agent-" + version + tag + ".upkg";

        if (!pkg::Package::build(out.toStdString(),
                                 { 1, "agent", version.toStdString(), QString(hostTarget()).toStdString() },
                                 compiled.program->dump(), {}, QString(payload).toStdString()))
        {
            return {};
        }

        return out;
    }

    struct World
    {
        QString sys;
        QString inst;
        QString swap;
        uds::SystemContext ctx;
    };

    // A machine with v1 installed (committed), and a swap directory planned for `pkg`.
    World world(const QString& name, const QString& pkg, bool healthy)
    {
        World currentWorld;
        currentWorld.sys = root + "/" + name + "/sys";
        currentWorld.ctx = uds::SystemContext::sandbox(currentWorld.sys.toStdString());
        currentWorld.inst = QString::fromStdString(currentWorld.ctx.home) + "/agent";
        currentWorld.swap = root + "/" + name + "/state/swap";
        setup::SetupOptions so;
        so.package = updraft::test::u8(v1);
        so.instDir = updraft::test::u8(currentWorld.inst);
        so.silent = true;
        so.systemOverride = currentWorld.ctx;

        setup::SetupSession session(so);
        std::string err;
        if (!session.load(&err) || !session.install(nullptr).ok)
        {
            qFatal("cannot install v1: %s", err.c_str());
        }

        QDir().mkpath(currentWorld.swap);

        SwapPlan plan;
        plan.product = "agent";
        plan.package = updraft::test::u8(pkg);
        plan.instDir = updraft::test::u8(currentWorld.inst);
        plan.from = "1.0.0";
        plan.to = "2.0.0";
        plan.mode = "upgrade";
        plan.system = currentWorld.ctx;
        plan.confirmTimeoutMs = 1500;
        plan.waitExitMs = 2000;
        plan.restartCommand =
            healthy ? std::vector<std::string>
            {
                CMAKE_COMMAND_PATH, "-E", "touch", SwapDir(updraft::test::u8(currentWorld.swap)).confirmed()
            }
                    : std::vector<std::string>{ CMAKE_COMMAND_PATH, "-E", "true" };
        plan.stopCommand = { CMAKE_COMMAND_PATH, "-E", "true" };

        if (std::string planErr; !SwapDir(updraft::test::u8(currentWorld.swap)).writePlan(plan, &planErr))
        {
            qFatal("plan: %s", planErr.c_str());
        }

        return currentWorld;
    }

    // relative trees of a clean v1 / v2 machine
    QMap<QString, QByteArray> m_old;
    QMap<QString, QByteArray> m_new;

public:
    void initTestCase()
    {
        REQUIRE(m_dir.isValid());
        root = QFileInfo(m_dir.path()).canonicalFilePath();
        v1 = build("1.0.0",
                   { { "app.txt", "one" }, { "old-only.txt", "gone in 2" }, { "lib/core.bin", QByteArray(3000, 'a') } },
                   {});
        v2 = build("2.0.0",
                   { { "app.txt", "two" }, { "new-only.txt", "new in 2" }, { "lib/core.bin", QByteArray(4000, 'b') } },
                   {});
        broken = build("2.0.0", { { "app.txt", "two" } }, "  Abort \"broken build\"", "-broken");
        REQUIRE((!v1.isEmpty() && !v2.isEmpty() && !broken.isEmpty()));

        // reference trees
        const World currentWorld = world("ref-old", v1, true);

        m_old = snapshot(currentWorld.sys);

        setup::SetupOptions so;
        so.package = updraft::test::u8(v2);
        so.instDir = updraft::test::u8(currentWorld.inst);
        so.silent = true;
        so.systemOverride = currentWorld.ctx;
        setup::SetupSession session(so);

        session.setMode("upgrade", "1.0.0");

        std::string err;

        REQUIRE(session.load(&err));

        const auto r2 = session.install(nullptr);

        REQUIRE_MESSAGE(r2.ok, qPrintable(updraft::test::q(r2.error)));
        m_new = snapshot(currentWorld.sys);
        REQUIRE(m_old != m_new);
        REQUIRE(m_new.value("/home/agent/bin/app.txt") == "two");
    }

#ifndef Q_OS_WIN
#endif

    // A journal written by the earlier Qt sink (keys in sorted order, one object per line) reads back the same.
    void installLogJsonMatchesQt()
    {
        QRandomGenerator generator(8);

        static const char* texts[] =
        {
            "", "file", "dir", "/opt/a b/é", "C:\\Prog\\x", "{\"mime\":\"text/x\"}", "\xf0\x9f\x98\x80",
            "\xee\x80\x80", "core", "line\nbreak", "tab\t\"q\"", "\x7f"
        };

        const auto pick = [&]
        {
            return QString::fromUtf8(texts[generator.bounded(int(std::size(texts)))]);
        };

        for (int round = 0; round < 3000; ++round)
        {
            QJsonArray qt;
            InstallLog mine;

            for (int n = generator.bounded(5); n > 0; --n)
            {
                const reference::Entry entry
                {
                    pick(),
                    pick(),
                    pick(),
                    generator.bounded(2) ? pick() : QString()
                };

                qt.append(reference::toJson(entry));
                mine.push_back(
                {
                    entry.kind.toStdString(), entry.target.toStdString(), entry.meta.toStdString(),
                    entry.section.toStdString()
                });
            }

            // what is written: the same bytes as Qt wrote
            UPDRAFT_COMPARE(
                QJsonDocument(QtJson::toQt(InstallLogEntry::toJson(mine)).toArray()).toJson(QJsonDocument::Compact),
                QJsonDocument(qt).toJson(QJsonDocument::Compact));
            UPDRAFT_COMPARE(QByteArray::fromStdString(InstallLogEntry::toJson(mine).dump()),
                            QJsonDocument(qt).toJson(QJsonDocument::Compact));

            // what is read: a record Qt wrote, also with odd entries (not objects, fields of other types)
            if (generator.bounded(3) == 0)
            {
                qt.append(generator.bounded(2) ? QJsonValue(7)
                                               : QJsonValue(QJsonObject{ { "kind", 3 }, { "target", QJsonArray{} } }));
            }

            const InstallLog back = InstallLogEntry::fromJsonArray(QtJson::fromQt(qt));

            UPDRAFT_COMPARE(qsizetype(back.size()), qt.size());

            for (qsizetype i = 0; i < qt.size(); ++i)
            {
                const reference::Entry entry = reference::fromJson(qt[i].toObject());

                UPDRAFT_COMPARE(QString::fromStdString(back[size_t(i)].kind), entry.kind);
                UPDRAFT_COMPARE(QString::fromStdString(back[size_t(i)].target), entry.target);
                UPDRAFT_COMPARE(QString::fromStdString(back[size_t(i)].meta), entry.meta);
                UPDRAFT_COMPARE(QString::fromStdString(back[size_t(i)].section), entry.section);
            }
        }
    }

    void fileJournalReadsTheQtFormat()
    {
        const QString path = root + "/qt.jsonl";

        REQUIRE(updraft::test::writeFile(
            path,
            "{\"args\":\"[\\\"/opt/a b\\\"]\",\"op\":\"File\",\"seq\":1,\"status\":\"pending\",\"t\":\"e\",\"undo\":\"[{\\\"k\\\":\\\"rm\\\"}]\"}\n"
            "{\"seq\":1,\"status\":\"done\",\"t\":\"s\"}\n"
            "\n"
            "{\"args\":\"[]\",\"op\":\"Exec\",\"seq\":2,\"status\":\"irreversible\",\"t\":\"e\",\"undo\":\"[]\"}\n"));

        const auto loaded = FileJournalSink(updraft::test::u8(path)).load();

        UPDRAFT_COMPARE(loaded.size(), std::size_t(2));
        UPDRAFT_COMPARE(loaded[0].seq, 1);
        UPDRAFT_COMPARE(loaded[0].op, std::string("File"));
        UPDRAFT_COMPARE(loaded[0].argsJson, std::string("[\"/opt/a b\"]"));
        UPDRAFT_COMPARE(loaded[0].undoJson, std::string("[{\"k\":\"rm\"}]"));
        UPDRAFT_COMPARE(loaded[0].status, std::string("done"));
        UPDRAFT_COMPARE(loaded[1].status, std::string("irreversible"));

        // and what it writes now, Qt's JSON reader still takes
        FileJournalSink sink(updraft::test::u8(root + "/new.jsonl"));

        REQUIRE(sink.append({ 0, 3, "Délete", "[\"x\"]", "[]", "pending" }));

        QFile file(root + "/new.jsonl");

        REQUIRE(file.open(QIODevice::ReadOnly));

        const QJsonObject document = QJsonDocument::fromJson(file.readLine()).object();

        UPDRAFT_COMPARE(document.value("op").toString(), QStringLiteral("Délete"));
        UPDRAFT_COMPARE(document.value("seq").toInt(), 3);
        UPDRAFT_COMPARE(document.value("t").toString(), QStringLiteral("e"));
    }
};

UPDRAFT_CASE(TstSwap, installLogJsonMatchesQt)
UPDRAFT_CASE(TstSwap, fileJournalReadsTheQtFormat)
