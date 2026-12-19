#include "updraft/base/Process.h"

#include <QProcess>
#include <chrono>
#include <QRandomGenerator>
#include <QtTest>

#ifndef _WIN32
#include <unistd.h>
#endif

using updraft::base::Process;

class TstBaseProcess : public QObject {
    Q_OBJECT
private slots:
    void runsAndCollectsOutput()
    {
        const auto r = Process::run("/bin/sh", {"-c", "echo out; echo err >&2; exit 3"});
        QVERIFY(r.started);
        QCOMPARE(r.exitCode, 3);
        QVERIFY(!r.ok());
        QCOMPARE(QString::fromStdString(r.output), QString("out\nerr\n"));
    }

    void findsProgramsInPath()
    {
        const auto r = Process::run("sh", {"-c", "printf hi"});
        QVERIFY2(r.ok(), r.error.c_str());
        QCOMPARE(r.output, std::string("hi"));
        QVERIFY(!Process::run("updraft-no-such-tool-here", {}).started);
        QVERIFY(!Process::findExecutable("sh").empty());
        QVERIFY(Process::findExecutable("updraft-no-such-tool-here").empty());
        QCOMPARE(Process::findExecutable("/bin/sh"), std::string("/bin/sh"));
        QVERIFY(Process::findExecutable("/etc/hosts").empty());   // a file, but not executable
    }

    // waiting before reading would deadlock once the pipe buffer is full
    void largeOutputDoesNotDeadlock()
    {
        const auto r = Process::run("/bin/sh", {"-c", "head -c 1048576 /dev/zero"});
        QVERIFY2(r.ok(), r.error.c_str());
        QCOMPARE(r.output.size(), std::size_t(1048576));
    }

    void stdinIsEmpty()
    {
        const auto r = Process::run("/bin/cat", {});
        QVERIFY(r.ok());
        QVERIFY(r.output.empty());
    }

    void timeoutKillsAndSignalsAreCrashes()
    {
        Process::Options o;
        o.timeoutMs = 300;
        QElapsedTimer t;
        t.start();
        const auto r = Process::run("/bin/sleep", {"30"}, o);
        QVERIFY(r.timedOut);
        QVERIFY(t.elapsed() < 5000);
        const auto k = Process::run("/bin/sh", {"-c", "kill -9 $$"});
        QVERIFY(k.crashed);
        QVERIFY(!k.ok());
    }

    void discardedOutputAndCancel()
    {
#ifndef _WIN32
        Process::Options quiet;
        quiet.discardOutput = true;
        const auto q = Process::run("/bin/sh", {"-c", "echo out; echo err >&2; exit 3"}, quiet);
        QVERIFY(q.started);
        QCOMPARE(q.exitCode, 3);
        QVERIFY(q.output.empty());
        // cancelled while it runs, with and without an output pipe
        for (const bool discard : {true, false}) {
            Process::Options o;
            o.discardOutput = discard;
            const auto start = std::chrono::steady_clock::now();
            o.cancelled = [&] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(150); };
            const auto r = Process::run("/bin/sleep", {"20"}, o);
            QVERIFY(r.started);
            QVERIFY(r.cancelled);
            QVERIFY(!r.ok());
            QVERIFY(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
        }
#endif
    }

    void workingDirStderrCapAndDetached()
    {
#ifndef _WIN32
        QTemporaryDir dir;
        const std::string d = QFileInfo(dir.path()).canonicalFilePath().toStdString();
        Process::Options o;
        o.workingDir = d;
        o.mergeStderr = false;
        o.discardStderr = true;
        const auto r = Process::run("/bin/sh", {"-c", "pwd -P; echo hidden >&2"}, o);
        QVERIFY(r.ok());
        QCOMPARE(QString::fromStdString(r.output), QString::fromStdString(d + "\n"));
        Process::Options cap;
        cap.maxOutput = 1000;
        const auto big = Process::run("/bin/sh", {"-c", "while :; do echo xxxxxxxxxxxxxxxxxxxxxxxx; done"}, cap);
        QVERIFY(big.outputTooLarge);
        QVERIFY(!big.crashed);
        QVERIFY(!big.ok());
        // a detached child runs on after the call returns, in the folder it was given
        std::string err;
        QVERIFY(Process::startDetached("/bin/sh", {"-c", "sleep 0.2; pwd -P > marker"}, d, &err));
        QTRY_VERIFY_WITH_TIMEOUT(QFile::exists(dir.filePath("marker")), 5000);
        QVERIFY(!Process::startDetached("/no/such/program", {}, "", &err));
        QVERIFY(!err.empty());
        // ...in a session of its own (like QProcess::startDetached), so it outlives this process's group: the swap
        // helper must survive the service manager stopping the agent
        QVERIFY(Process::startDetached("/bin/sh", {"-c", "ps -o pgid= -p $$ | tr -d ' ' > group; echo $$ > self"}, d, &err));
        QTRY_VERIFY_WITH_TIMEOUT(QFile(dir.filePath("self")).size() > 0, 5000);
        QTRY_VERIFY_WITH_TIMEOUT(QFile(dir.filePath("group")).size() > 0, 5000);
        const auto read = [&](const char *n) { QFile f(dir.filePath(n)); f.open(QIODevice::ReadOnly); return f.readAll().trimmed().toLongLong(); };
        QCOMPARE(read("group"), read("self"));   // a session leader leads its own group
        QVERIFY(read("group") != qint64(::getpgrp()));
#endif
    }

    void environmentAndStreamedOutput()
    {
#ifdef _WIN32
        QSKIP("POSIX tools");
#else
        updraft::base::Environment env;
        env.insert("ONLY", "this");
        env.insert("EMPTY", "");
        QCOMPARE(env.entries(), std::vector<std::string>({"EMPTY=", "ONLY=this"}));
        Process::Options o;
        o.environment = env;
        std::string streamed;
        o.onOutput = [&](std::string_view b) { streamed.append(b); };
        const auto r = Process::run("/usr/bin/env", {}, o);
        QVERIFY(r.ok());
        QVERIFY(r.output.empty());
        QCOMPARE(streamed, std::string("EMPTY=\nONLY=this\n"));
        qputenv("UPDRAFT_ENV_PROBE", "1");
        QCOMPARE(updraft::base::Environment::system().value("UPDRAFT_ENV_PROBE"), std::string("1"));
        qunsetenv("UPDRAFT_ENV_PROBE");
        QVERIFY(Process::isAlive(Process::currentPid()));
        QVERIFY(!Process::isAlive(0));
#endif
    }

    // A child that prints nothing is still stopped promptly when cancelled.
    void cancelIsSeenWithoutOutput()
    {
#ifdef _WIN32
        QSKIP("POSIX tools");
#else
        Process::Options o;
        const auto start = std::chrono::steady_clock::now();
        o.cancelled = [&] { return std::chrono::steady_clock::now() - start > std::chrono::milliseconds(200); };
        const auto r = Process::run("/bin/sleep", {"30"}, o);
        QVERIFY(r.cancelled);
        QVERIFY(std::chrono::steady_clock::now() - start < std::chrono::seconds(5));
#endif
    }

    void executableDirIsThisTestsFolder()
    {
        QCOMPARE(QString::fromStdString(Process::executableDir()), QCoreApplication::applicationDirPath());
        QCOMPARE(QString::fromStdString(Process::executablePath()), QCoreApplication::applicationFilePath());
#ifndef _WIN32   // Windows reads its own UTF-16 command line instead
        char a0[] = "prog", a1[] = "--dir", a2[] = "/opt/My App";
        char *argv[] = {a0, a1, a2, nullptr};
        QCOMPARE(Process::arguments(3, argv), (std::vector<std::string>{"--dir", "/opt/My App"}));
        QVERIFY(Process::arguments(0, argv).empty());
#endif
#ifndef _WIN32
        // forwarded output reaches the parent's stdout, so nothing is collected
        Process::Options o;
        o.forwardOutput = true;
        const Process::Outcome r = Process::run("/bin/sh", {"-c", "echo forwarded; exit 3"}, o);
        QVERIFY(r.started && r.output.empty());
        QCOMPARE(r.exitCode, 3);
#endif
    }

    void splitCommandAgreesWithQt()
    {
        QCOMPARE(Process::splitCommand("codesign -s \"Developer ID Application: A O'B (T)\" {file}"),
                 (std::vector<std::string>{"codesign", "-s", "Developer ID Application: A O'B (T)", "{file}"}));
        QCOMPARE(Process::splitCommand("a \"\"\"b\"\"\" c"), (std::vector<std::string>{"a", "\"b\"", "c"}));
        // Unicode spaces split words too (QChar::isSpace), and invalid UTF-8 reads as U+FFFD
        const char *alphabet[] = {"a", "b", " ", "\"", "'", "\t", "\n", "\\", "x", "{", "}", "\u00a0", "\u3000", "\u2028", "\u0085",
                                  "\u00e9", "\U0001F600", "\xff", "\x0b"};
        auto *rng = QRandomGenerator::global();
        for (int i = 0; i < 20000; ++i) {
            std::string cmd;
            const int n = int(rng->bounded(24));
            for (int k = 0; k < n; ++k) cmd += alphabet[rng->bounded(int(std::size(alphabet)))];
            std::vector<std::string> qt;
            for (const QString &a : QProcess::splitCommand(QString::fromStdString(cmd))) qt.push_back(a.toStdString());
            QVERIFY2(Process::splitCommand(cmd) == qt, cmd.c_str());
        }
    }
};

QTEST_GUILESS_MAIN(TstBaseProcess)
#include "tst_base_process.moc"
